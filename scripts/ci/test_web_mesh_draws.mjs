import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import test from 'node:test';
import vm from 'node:vm';

const source = await readFile(new URL('../../Funke-Engine/src/Graphics/Renderer3DMeshes.cpp', import.meta.url), 'utf8');
const body = source.match(/EM_JS\(void, FunkeWeb_DrawMeshes,[^\n]+\{([\s\S]*?)\n\s*\}\);/)[1];

function encode(draws) {
  const calls = [];
  const pass = {};
  for (const method of ['setVertexBuffer', 'setIndexBuffer', 'setPipeline', 'setBindGroup', 'drawIndexed']) {
    pass[method] = (...args) => calls.push([method, ...args]);
  }
  const memory = new Uint32Array(4 + 10 * draws.length);
  memory.set(draws.flat(), 4);
  vm.runInNewContext(body, {
    HEAPU32: memory, passHandle: 1, instances: 2, draws: 16, count: draws.length,
    WebGPU: { getJsObject: id => id === 1 ? pass : 'handle' + id },
  });
  return calls;
}

test('Web mesh draws preserve offsets and reuse bindings until the pipeline or resource changes', () => {
  const draw = [3, 4, 5, 6, 7, 120, 8, 23, 12, 9];
  assert.deepEqual(encode([
    draw, draw,
    [10, 4, 5, 6, 7, 21, 1, 0, 0, 9],
    [10, 11, 12, 13, 14, 33, 2, 4, 6, 15],
  ]), [
    ['setVertexBuffer', 1, 'handle2'],
    ['setPipeline', 'handle3'],
    ['setBindGroup', 0, 'handle4'],
    ['setBindGroup', 1, 'handle5'],
    ['setBindGroup', 3, 'handle9'],
    ['setVertexBuffer', 0, 'handle6'],
    ['setIndexBuffer', 'handle7', 'uint32'],
    ['drawIndexed', 120, 8, 12, 0, 23],
    ['drawIndexed', 120, 8, 12, 0, 23],
    ['setPipeline', 'handle10'],
    ['setBindGroup', 0, 'handle4'],
    ['setBindGroup', 1, 'handle5'],
    ['drawIndexed', 21, 1, 0, 0, 0],
    ['setBindGroup', 0, 'handle11'],
    ['setBindGroup', 1, 'handle12'],
    ['setBindGroup', 3, 'handle15'],
    ['setVertexBuffer', 0, 'handle13'],
    ['setIndexBuffer', 'handle14', 'uint32'],
    ['drawIndexed', 33, 2, 6, 0, 4],
  ]);
});

test('depth-only draws skip absent material and reflection bindings', () => {
  assert.deepEqual(encode([[3, 4, 0, 5, 6, 42, 2, 1, 0, 0]]), [
    ['setVertexBuffer', 1, 'handle2'],
    ['setPipeline', 'handle3'],
    ['setBindGroup', 0, 'handle4'],
    ['setVertexBuffer', 0, 'handle5'],
    ['setIndexBuffer', 'handle6', 'uint32'],
    ['drawIndexed', 42, 2, 0, 0, 1],
  ]);
});
