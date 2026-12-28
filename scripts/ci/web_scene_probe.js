// Hold the next game frame until Playwright has captured the composited canvas.
window.scene = {frame: 0, paused: 0, frames: {}, errors: [], samples: {}};
const tick = window.requestAnimationFrame.bind(window);
window.requestAnimationFrame = callback => tick(function run(time) {
    if (scene.paused) return tick(run);
    callback(time);
});
const log = console.log;
console.log = function (...args) {
    const marker = /^WEBSCENE (\d+)/.exec(args[0]);
    if (marker) {
        scene.frame = Number(marker[1]);
        if ([32, 120, 122, 124, 132, 136].includes(scene.frame)) scene.paused = scene.frame;
    }
    log.apply(console, args);
};
const device = GPUAdapter.prototype.requestDevice;
GPUAdapter.prototype.requestDevice = async function (desc) {
    const result = await device.call(this, desc);
    scene.adapter = [this.info.vendor, this.info.architecture];
    result.addEventListener("uncapturederror", event => scene.errors.push(event.error.message));
    return result;
};
const samples = new WeakMap();
const create = GPUDevice.prototype.createRenderPipeline;
GPUDevice.prototype.createRenderPipeline = function (desc) {
    if (location.search === "?reject" && desc.label === "renderer3d-custom-pick-pipeline")
        desc.fragment.entryPoint = "missingPickEntry";
    const pipeline = create.call(this, desc);
    if (desc.label?.startsWith("renderer3d-particle-"))
        samples.set(pipeline, desc.multisample?.count || 1);
    return pipeline;
};
const active = new WeakMap();
function count(key) {
    const frame = scene.frames[scene.frame] ??= {};
    frame[key] = (frame[key] || 0) + 1;
}
for (const type of [GPUComputePassEncoder, GPURenderPassEncoder]) {
    const bind = type.prototype.setPipeline;
    type.prototype.setPipeline = function (pipeline) {
        active.set(this, pipeline.label);
        if (samples.has(pipeline)) scene.samples[scene.frame] = samples.get(pipeline);
        return bind.call(this, pipeline);
    };
}
for (const [type, name] of [[GPUComputePassEncoder, "dispatchWorkgroups"],
                            [GPURenderPassEncoder, "draw"], [GPURenderPassEncoder, "drawIndirect"]]) {
    const original = type.prototype[name];
    type.prototype[name] = function (...args) {
        const label = active.get(this);
        if (label === "renderer3d-morph-skinning" || label?.startsWith("gpu-particles-") || label?.startsWith("renderer3d-particle-"))
            count(label + "/" + name);
        return original.apply(this, args);
    };
}
