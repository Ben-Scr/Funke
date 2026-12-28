// The scene window on the home page. The fragment shader is the engine's own post-processing pass
// (Funke-Engine/src/Graphics/Shaders/PostProcessing.hpp) carried over from WGSL to GLSL.
(() => {
  const shell = document.querySelector(".editor");
  if (!shell) return;

  const FRAGMENT = `
precision highp float;
varying vec2 uv;
uniform sampler2D scene;
uniform vec2 size;          // of the canvas, in pixels
uniform vec4 crop;          // scale and offset that make the picture cover the canvas
uniform vec4 grading;       // exposure, contrast, saturation, temperature
uniform vec4 lens;          // tint, chromatic aberration, grain, time
uniform vec4 frame;         // vignette intensity, smoothness, block size, unused
vec3 grade(vec3 c) {
  c *= exp2(grading.x);
  c.r += grading.w * 0.1; c.b -= grading.w * 0.1; c.g += lens.x * 0.1;
  c = max(c, 0.0);
  c = max((c - 0.5) * grading.y + 0.5, 0.0);
  float luma = dot(c, vec3(0.2126, 0.7152, 0.0722));
  return mix(vec3(luma), c, grading.z);
}
vec3 shade(vec2 p) { return grade(texture2D(scene, clamp(p, 0.0, 1.0) * crop.xy + crop.zw).rgb); }
float hash21(vec2 p) {
  vec2 q = fract(p * vec2(123.34, 456.21));
  vec2 r = q + dot(q, q + 78.233);
  return fract(r.x * r.y);
}
void main() {
  vec2 p = uv;
  if (frame.z > 1.5) { vec2 cells = size / frame.z; p = (floor(p * cells) + 0.5) / cells; }
  vec2 offset = (p - 0.5) * lens.y * 0.05;
  vec3 c = vec3(shade(p + offset).r, shade(p).g, shade(p - offset).b);
  float r = length(p - 0.5) * 1.4142;
  float inner = 1.0 - frame.x;
  c = mix(c, vec3(0.0), smoothstep(inner, inner + max(frame.y, 0.0001), r) * step(0.001, frame.x));
  c += (hash21(p * 1000.0 + lens.w * vec2(17.0, 23.0)) - 0.5) * lens.z;
  gl_FragColor = vec4(c, 1.0);
}`;
  const VERTEX = "attribute vec2 position; varying vec2 uv; void main() { uv = vec2(position.x, -position.y) * 0.5 + 0.5; gl_Position = vec4(position, 0.0, 1.0); }";

  // Neutral values: a setting only shows up in the script once it differs from these.
  const NEUTRAL = { exposure: 0, contrast: 1, saturation: 1, temperature: 0, tint: 0, vignette: 0, smoothness: 0.3, chroma: 0, grain: 0, block: 1 };
  const EFFECTS = [
    ["ColorGrading", "grading", { exposure: "Exposure", contrast: "Contrast", saturation: "Saturation", temperature: "Temperature", tint: "Tint" }],
    ["Vignette", "vignette", { vignette: "Intensity", smoothness: "Smoothness" }],
    ["ChromaticAberration", "fringe", { chroma: "Intensity" }],
    ["Grain", "grain", { grain: "Intensity" }],
    ["Pixelated", "pixels", { block: "BlockSize" }],
  ];

  const canvas = shell.querySelector("canvas");
  const picture = shell.querySelector(".view img");
  const code = shell.querySelector(".script code");
  const play = shell.querySelector(".play");
  const enabled = shell.querySelector("#effects-on");
  const sliders = [...shell.querySelectorAll("input[type=range]")];
  const scenes = [...shell.querySelectorAll(".scenes button")];
  const values = {};
  const textures = new Map();
  let playing = !matchMedia("(prefers-reduced-motion: reduce)").matches;
  let visible = true, clock = 0, last = 0, queued = false, texture = null;

  const gl = canvas.getContext("webgl", { alpha: false, antialias: false });
  let uniforms = null;
  if (gl) {
    const program = gl.createProgram();
    for (const [type, source] of [[gl.VERTEX_SHADER, VERTEX], [gl.FRAGMENT_SHADER, FRAGMENT]]) {
      const shader = gl.createShader(type);
      gl.shaderSource(shader, source);
      gl.compileShader(shader);
      gl.attachShader(program, shader);
    }
    gl.linkProgram(program);
    if (gl.getProgramParameter(program, gl.LINK_STATUS)) {
      gl.useProgram(program);
      gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
      gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 3, -1, -1, 3]), gl.STATIC_DRAW);
      const position = gl.getAttribLocation(program, "position");
      gl.enableVertexAttribArray(position);
      gl.vertexAttribPointer(position, 2, gl.FLOAT, false, 0, 0);
      uniforms = {};
      for (const name of ["size", "crop", "grading", "lens", "frame"]) uniforms[name] = gl.getUniformLocation(program, name);
    }
  }
  if (!uniforms) shell.classList.add("no-webgl");

  const number = (value, step) => value.toFixed(step >= 1 ? 0 : 2);

  function writeScript() {
    const span = (kind, text) => `<span class="${kind}">${text}</span>`;
    const lines = [`${span("keyword", "var")} post = ${span("call", "GetComponent")}&lt;${span("type", "PostProcessing2D")}&gt;()!;`];
    if (enabled.checked) {
      for (const [effect, name, fields] of EFFECTS) {
        const changed = Object.entries(fields).filter(([key]) => Math.abs(values[key] - NEUTRAL[key]) > 0.001);
        if (!changed.length || (effect === "Vignette" && !values.vignette)) continue;
        lines.push("", `${span("keyword", "var")} ${name} = post.${effect};`, `${name}.Enabled = ${span("keyword", "true")};`);
        for (const [key, field] of changed) {
          lines.push(`${name}.${field} = ${span("number", number(values[key], key === "block" ? 1 : 0.01) + (key === "block" ? "" : "f"))};`);
        }
        lines.push(`post.${effect} = ${name};`);
      }
    }
    if (lines.length === 1) lines.push("", span("comment", "// Every effect is off. Move a slider."));
    code.innerHTML = lines.join("\n");
  }

  function draw() {
    queued = false;
    if (!uniforms || !texture) return;
    const ratio = Math.min(devicePixelRatio || 1, 1.5);
    const width = Math.round(canvas.clientWidth * ratio), height = Math.round(canvas.clientHeight * ratio);
    if (!width || !height) return;
    if (canvas.width !== width || canvas.height !== height) { canvas.width = width; canvas.height = height; }
    gl.viewport(0, 0, width, height);
    // Cover the window like CSS object-fit, with room for a slow drift while playing.
    const aspect = width / height / (picture.naturalWidth / picture.naturalHeight || 16 / 9);
    const zoom = 0.95, scaleX = Math.min(1, aspect) * zoom, scaleY = Math.min(1, 1 / aspect) * zoom;
    const driftX = Math.sin(clock * 0.21) * (1 - zoom) / 2, driftY = Math.sin(clock * 0.33) * (1 - zoom) / 2;
    const v = enabled.checked ? values : NEUTRAL;
    gl.bindTexture(gl.TEXTURE_2D, texture);
    gl.uniform2f(uniforms.size, width, height);
    gl.uniform4f(uniforms.crop, scaleX, scaleY, (1 - scaleX) / 2 + driftX, (1 - scaleY) / 2 + driftY);
    gl.uniform4f(uniforms.grading, v.exposure, v.contrast, v.saturation, v.temperature);
    gl.uniform4f(uniforms.lens, v.tint, v.chroma, v.grain, clock % 60);
    gl.uniform4f(uniforms.frame, v.vignette, v.smoothness, v.block * ratio, 0);
    gl.drawArrays(gl.TRIANGLES, 0, 3);
    shell.classList.add("live");
  }

  function tick(now) {
    clock += Math.min((now - last) / 1000, 0.1);
    last = now;
    draw();
    if (playing && visible && !document.hidden) requestAnimationFrame(tick);
    else running = false;
  }
  let running = false;
  function run() {
    if (running || !playing || !visible || document.hidden || !uniforms) return;
    running = true;
    last = performance.now();
    requestAnimationFrame(tick);
  }
  function redraw() {
    if (running || queued) return;
    queued = true;
    requestAnimationFrame(draw);
  }

  function setSlider(slider, value) {
    values[slider.name] = value;
    slider.value = value;
    slider.style.setProperty("--fill", `${(value - slider.min) / (slider.max - slider.min) * 100}%`);
    slider.nextElementSibling.textContent = number(value, +slider.step);
  }
  function setLook(look) {
    for (const slider of sliders) setSlider(slider, look[slider.name] ?? NEUTRAL[slider.name]);
    writeScript();
    redraw();
  }

  function show(button) {
    for (const other of scenes) other.setAttribute("aria-pressed", String(other === button));
    shell.querySelector(".scene-name").textContent = button.textContent.trim();
    const source = button.dataset.src;
    setLook(JSON.parse(button.dataset.look));
    picture.alt = button.dataset.alt;
    if (textures.has(source)) { texture = textures.get(source); picture.src = source; redraw(); return; }
    const image = new Image();
    image.onload = () => {
      if (uniforms) {
        const made = gl.createTexture();
        gl.bindTexture(gl.TEXTURE_2D, made);
        try { gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGB, gl.RGB, gl.UNSIGNED_BYTE, image); }
        catch { shell.classList.add("no-webgl"); }      // pages opened from disk may not read pictures
        for (const [key, value] of [[gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE], [gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE], [gl.TEXTURE_MIN_FILTER, gl.LINEAR], [gl.TEXTURE_MAG_FILTER, gl.LINEAR]])
          gl.texParameteri(gl.TEXTURE_2D, key, value);
        textures.set(source, made);
      }
      if (button.getAttribute("aria-pressed") !== "true") return;
      picture.src = source;
      texture = textures.get(source) || null;
      redraw();
    };
    image.src = source;
  }

  for (const slider of sliders) slider.addEventListener("input", () => { setSlider(slider, +slider.value); writeScript(); redraw(); });
  for (const slider of sliders) slider.addEventListener("dblclick", () => { setSlider(slider, NEUTRAL[slider.name]); writeScript(); redraw(); });
  for (const button of scenes) button.addEventListener("click", () => show(button));
  enabled.addEventListener("change", () => { shell.classList.toggle("effects-off", !enabled.checked); writeScript(); redraw(); });
  shell.querySelector(".reset").addEventListener("click", () => setLook(NEUTRAL));
  function setPlaying(on) {
    playing = on;
    play.setAttribute("aria-pressed", String(on));
    play.setAttribute("aria-label", on ? "Pause" : "Play");
    run();
  }
  play.addEventListener("click", () => setPlaying(!playing));
  document.addEventListener("visibilitychange", run);
  addEventListener("resize", redraw);
  new IntersectionObserver(([entry]) => { visible = entry.isIntersecting; run(); }).observe(canvas);
  setPlaying(playing);
  show(scenes[0]);
})();

// Tabs of the language example, and videos that only play while you can see them.
for (const tabs of document.querySelectorAll("[role=tablist]")) {
  const all = [...tabs.querySelectorAll("[role=tab]")];
  const select = (tab, focus) => {
    for (const other of all) {
      const on = other === tab;
      other.setAttribute("aria-selected", String(on));
      other.tabIndex = on ? 0 : -1;
      document.getElementById(other.getAttribute("aria-controls")).hidden = !on;
    }
    if (focus) tab.focus();
  };
  for (const tab of all) tab.addEventListener("click", () => select(tab));
  tabs.addEventListener("keydown", (event) => {
    const step = { ArrowRight: 1, ArrowLeft: -1 }[event.key];
    if (step) select(all[(all.indexOf(document.activeElement) + step + all.length) % all.length], true);
  });
}
{
  const still = matchMedia("(prefers-reduced-motion: reduce)").matches;
  const watcher = new IntersectionObserver((entries) => {
    for (const { target, isIntersecting } of entries) isIntersecting ? target.play().catch(() => {}) : target.pause();
  }, { threshold: 0.25 });
  for (const video of document.querySelectorAll("video[data-loop]")) still ? (video.controls = true) : watcher.observe(video);
}
