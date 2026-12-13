// The turntable the Pokédex and the Customize page draw a model on (hsd-model.js's, with model-rig.js and
// hsd-material.js): drag or the arrow keys turn it, the wheel zooms, a double click puts it back. It draws only
// while something moves, and dispose() frees every GPU resource and the WebGL context.
import * as THREE from '../node_modules/three/build/three.module.js';
import { createRig, placeTexture } from './model-rig.js';
import { createLighting, createMaterial, createTexture } from './hsd-material.js';
import { createParticles } from './pbr-particles.js';

// The scene's lights, as the turntable sees them: an ambient light, the main light from above and in front, and a
// dim one from behind, below. The game's materials mix ambient and lights the way GX lighting does.
export const AMBIENT_LIGHT = [0.8, 0.8, 0.82];
export const SCENE_LIGHTS = [{ direction: [-0.6, 1.4, 1.6], color: [0.78, 0.78, 0.76] }, { direction: [0.7, -0.5, -1.2], color: [0.22, 0.22, 0.26] }];
// The game's blink (gs_range_801DE698.c): none for 10 frames after the last, then a chance each 60th of a second
// that grows to 1 in 60 by the first second and is certain after three; the blink plays at half speed.
const BLINK_TICK = 1000 / 60, BLINK_RATE = 0.5;
const blinkChance = ticks => (ticks < 10 ? 0 : ticks < 60 ? ((ticks - 10) / 50) * (2 - (ticks - 10) / 50) / 60 : ticks < 180 ? 1 / 60 : 1);
const VIEW = { yaw: -0.45, pitch: 0.12 }, FOV = 30;
// A portrait (the Story editor's trainers): nearly face on, framed on the top of the model, its head and shoulders
const PORTRAIT = { yaw: -0.3, pitch: 0.06, span: 0.4, margin: 1.08 };
// Some drivers give out under a steady load, so the model moves for this long after the
// player last did something, then holds still until they come back to it.
const IDLE_MS = 15000;
// A Battle Revolution model's fire, gas and sparkles (pbr-particles.js) step 60 times a second, as in the game, and
// are drawn as often; it warms up for a second first, so its flames are already going when it's shown.
const PARTICLE_RATE = 60, PARTICLE_WARMUP = 60, PARTICLE_CATCH_UP = 6;

// --- The 3D view ---------------------------------------------------------------------

// `onFrame(frame, frames)` hears each frame of the motion drawn, for a page that shows where it is. A `portrait` viewer
// never draws by itself: it frames each model on its head and shoulders, and portraitPicture() draws it and gives the picture.
export function createViewer(canvas, { onFrame = null, portrait = false } = {}) {
  const renderer = new THREE.WebGLRenderer({ canvas, antialias: true, alpha: true });
  renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
  renderer.outputColorSpace = THREE.SRGBColorSpace;
  renderer.setClearColor(0x000000, 0);
  const scene = new THREE.Scene(), camera = new THREE.PerspectiveCamera(FOV, 1, 0.1, 1000), turntable = new THREE.Group();
  scene.add(turntable);
  const lighting = createLighting(), sceneLights = SCENE_LIGHTS.map(({ direction }) => new THREE.Vector3(...direction).normalize());
  lighting.ambientLight.value.setRGB(...AMBIENT_LIGHT);
  SCENE_LIGHTS.forEach(({ color }, i) => lighting.lightColor.value[i].setRGB(...color));

  // The ground a walking Pokémon goes over: lines across it, sliding back under its feet as fast as it goes forward
  const GROUND_LINES = 13, ground = new THREE.LineSegments(new THREE.BufferGeometry(), new THREE.LineBasicMaterial({ color: 0x8f97a8, transparent: true, opacity: 0.32, depthWrite: false }));
  ground.visible = false;
  ground.renderOrder = -1;
  turntable.add(ground);

  const view = { ...(portrait ? { yaw: PORTRAIT.yaw, pitch: PORTRAIT.pitch } : VIEW), distance: 10, min: 4, max: 30, home: 10 };
  let shown = null, disposed = false, dragging = null;
  const turn = (yaw, pitch) => {
    view.yaw += yaw;
    view.pitch = Math.max(-0.7, Math.min(1.1, view.pitch + pitch));
  };

  const toView = new THREE.Matrix4(), centered = new THREE.Matrix4();
  function place() {
    turntable.rotation.y = view.yaw;
    camera.position.set(0, Math.sin(view.pitch) * view.distance, Math.cos(view.pitch) * view.distance);
    camera.lookAt(0, 0, 0);
    camera.updateMatrixWorld();
    turntable.updateMatrixWorld();
    // The lights stay put in the room while the Pokémon turns; the materials take them in the camera's space
    sceneLights.forEach((direction, i) => lighting.lightDir.value[i].copy(direction).transformDirection(camera.matrixWorldInverse));
    // Billboards face the camera wherever it is
    if (shown?.rig.billboards) {
      toView.multiplyMatrices(camera.matrixWorldInverse, turntable.matrixWorld).multiply(centered);
      shown.posed = false;
    }
  }

  // The texture tracks of a clip at a frame: each moves one layer of one material
  function placeLayers(clip, index) {
    for (const { material, layer, values } of clip.materials) {
      const source = shown.sources[material].layers[layer];
      for (const each of shown.materials[material]) {
        const xform = each.uniforms[`xform${layer}`]?.value;
        if (xform) placeTexture(xform, source, values[index * 4], values[index * 4 + 1], values[index * 4 + 2], values[index * 4 + 3]);
      }
    }
  }

  function showFrame(index) {
    if (!shown) return;
    const { rig, clip, jointCount } = shown;
    if (clip) {
      const at = index * jointCount * 9;
      shown.values = clip.values.subarray(at, at + jointCount * 9);
      placeLayers(clip, index);
      // A material's alpha track: Battle Revolution models show one mesh of two this way (Honchkrow's folded or open
      // wings), and Gastly's gas is see-through but for its texture's
      for (const { material, values } of clip.alphas || [])
        for (const each of shown.materials[material]) each.uniforms.alpha.value = values[index];
    }
    if (shown.blinking) placeLayers(shown.blink, shown.blinking.frame);
    rig.pose(shown.values, rig.billboards ? toView : null);
    shown.posed = true;
    shown.particles?.place(rig.world);
  }

  // The motion's particle keys from the frame after `from` to `to`, round the end when it has looped
  function playKeys(from, to) {
    const keys = shown?.clip?.particleKeys;
    if (!shown.particles || !keys?.length || from === to) return;
    const crossed = frame => (from < to ? frame > from && frame <= to : frame > from || frame <= to);
    for (const { frame, joint, what } of keys) if (crossed(frame)) shown.particles.key(joint, what);
  }

  // The effects' steps since they were last stepped, and their quads facing the camera
  const cameraRight = new THREE.Vector3(), cameraUp = new THREE.Vector3(), unturn = new THREE.Quaternion();
  function stepParticles(now, still) {
    const { particles } = shown;
    if (!still) {
      const due = Math.floor((now - shown.particleTime) * PARTICLE_RATE / 1000);
      // (after a pause or a hidden page it goes on from where it was, not every step it missed)
      shown.particleTime = due > PARTICLE_CATCH_UP ? now : shown.particleTime + due * 1000 / PARTICLE_RATE;
      particles.step(Math.min(due, PARTICLE_CATCH_UP));
    } else shown.particleTime = now;
    unturn.copy(turntable.quaternion).invert();
    cameraRight.setFromMatrixColumn(camera.matrixWorld, 0).applyQuaternion(unturn);
    cameraUp.setFromMatrixColumn(camera.matrixWorld, 1).applyQuaternion(unturn);
    particles.draw(cameraRight.toArray(), cameraUp.toArray());
  }

  function clearModel() {
    if (!shown) return;
    for (const { mesh, geometry } of shown.rig.meshes) {
      turntable.remove(mesh);
      geometry.dispose();
    }
    for (const list of shown.materials) for (const material of list) material.dispose();
    if (shown.particles) {
      turntable.remove(shown.particles.group);
      shown.particles.dispose();
    }
    for (const texture of shown.textures) {
      texture.dispose();
      if (texture.image instanceof ImageBitmap) texture.image.close();
    }
    shown = null;
    ground.visible = false;
  }

  // `data` is hsd-model.js's model, `clip` its opening motion; `blink` the eye animation the game plays over its idle,
  // and `shiny` the shiny filter to draw it with, if any.
  function setModel(data, clip, { blink = null, shiny = null } = {}) {
    clearModel();
    const { rig, textures, materials } = buildModel(data, turntable, lighting, shiny);
    shown = { rig, clip, jointCount: data.joints.length, materials, sources: data.materials, textures, values: undefined, blink, blinking: null, ticks: 0, lastTick: 0,
      particles: data.particles ? createParticles(data.particles) : null, particleTime: 0, keyFrame: -1 };
    place();
    showFrame(0);

    // Framed from its first pose, so the whole Pokémon is in view at any turn: what of it can be seen then (a mesh
    // whose material is clear, with no texture to give it alpha, is hidden)
    const seen = ({ shape, mesh }) => {
      const source = data.materials[shape.material];
      return mesh.material.uniforms.alpha.value > 0.01 || source.layers.some(layer => layer.alphaOp === 4 || layer.alphaOp === 6 || (layer.alphaOp === 2 && layer.blending > 0.01));
    };
    const box = new THREE.Box3();
    for (const each of rig.meshes) {
      if (!seen(each)) continue;
      each.geometry.computeBoundingBox();
      box.union(each.geometry.boundingBox);
    }
    shown.seen = box.isEmpty() ? rig.meshes : rig.meshes.filter(seen);
    if (box.isEmpty()) for (const { geometry } of rig.meshes) { geometry.computeBoundingBox(); box.union(geometry.boundingBox); }
    // its flames too, once they're going (Rapidash's mane rises well above its head)
    if (shown.particles) {
      playKeys(-1, 0);
      shown.keyFrame = 0;
      shown.particles.step(PARTICLE_WARMUP);
      shown.particles.extend(box);
    }
    const center = box.getCenter(new THREE.Vector3()), size = box.getSize(new THREE.Vector3());
    let radius = Math.max(size.x, size.y, size.z) / 2;
    if (portrait) {
      radius = size.y * PORTRAIT.span / 2;
      center.y = box.max.y - radius;
    }
    centered.makeTranslation(-center.x, -center.y, -center.z);
    for (const { mesh } of rig.meshes) mesh.position.copy(center).negate();
    if (shown.particles) {
      shown.particles.group.position.copy(center).negate();
      turntable.add(shown.particles.group);
    }
    shown.radius = radius;
    shown.center = center;
    view.home = 0;
    standBack(radius);
    frame = 0;
    wake();
    redraw();
  }

  // The camera as far off as shows a model this big; as near to that as it was before, when the player has zoomed
  function standBack(radius) {
    const half = THREE.MathUtils.degToRad(FOV / 2), home = radius / Math.tan(Math.min(half, Math.atan(Math.tan(half) * camera.aspect))) * (portrait ? PORTRAIT.margin : 1.3);
    view.distance = view.home ? view.distance * home / view.home : home;
    view.home = home;
    view.min = home * 0.35;
    view.max = home * 2.2;
    camera.near = home / 50;
    camera.far = home * 12;
    camera.updateProjectionMatrix();
  }

  // `blinks`: whether the game would blink in this motion (its idle). `walks`: it goes forward as it plays, over a ground
  // that slides back under it (the clip's speed, in the model's units a frame; 0 for one that doesn't touch it)
  function setClip(clip, { blinks = false, walks = false } = {}) {
    if (!shown) return;
    shown.clip = clip;
    layGround(walks && clip ? clip : null);
    shown.blinks = blinks;
    shown.blinking = null;
    frame = 0;
    // the new motion's keys from its first frame, which say what each effect does in it
    if (shown.particles) {
      shown.particles.reset();
      shown.keyFrame = -1;
    }
    wake();
    redraw();
  }

  function layGround(clip) {
    const { center, rig } = shown, middle = center.clone();
    let { radius } = shown;
    ground.visible = Boolean(clip);
    if (clip) {
      // where it is all through it: a bird that flies higher in its idle is in the middle as it walks, too, and a snake
      // that coils up in it is all in view stretched out
      const box = new THREE.Box3();
      for (const part of [0, 0.25, 0.5, 0.75]) {
        showFrame(Math.floor(part * clip.frames));
        for (const { geometry } of shown.seen) { geometry.computeBoundingBox(); box.union(geometry.boundingBox); }
      }
      showFrame(0);
      if (!box.isEmpty()) {
        const size = box.getSize(new THREE.Vector3());
        box.getCenter(middle);
        radius = Math.max(radius, Math.max(size.x, size.y, size.z) / 2);
      }
      const step = radius * 0.4, wide = radius * 1.3, at = [];
      for (let k = 0; k < GROUND_LINES; k++) at.push(-wide, 0, (k - (GROUND_LINES - 1) / 2) * step, wide, 0, (k - (GROUND_LINES - 1) / 2) * step);
      ground.geometry.setAttribute('position', new THREE.Float32BufferAttribute(at, 3));
      ground.position.set(0, -middle.y, 0);
      shown.ground = { step, speed: clip.speed || radius * 0.05 };
    }
    standBack(radius);
    for (const { mesh } of rig.meshes) mesh.position.copy(middle).negate();
    shown.particles?.group.position.copy(middle).negate();
    centered.makeTranslation(-middle.x, -middle.y, -middle.z);
  }

  // The game's blink: the chance is rolled each 60th of a second while it isn't blinking
  function stepBlink(now) {
    if (!shown?.blink || !shown.blinks) return false;
    const { blink } = shown;
    if (shown.blinking) {
      const at = Math.floor((now - shown.blinking.start) / 1000 * blink.fps * BLINK_RATE);
      if (at >= blink.frames) { shown.blinking = null; shown.ticks = 0; return true; }
      if (at !== shown.blinking.frame) { shown.blinking.frame = at; return true; }
      return false;
    }
    if (!shown.lastTick || now - shown.lastTick > 500) shown.lastTick = now;
    for (; now - shown.lastTick >= BLINK_TICK; shown.lastTick += BLINK_TICK) {
      shown.ticks++;
      if (Math.random() < blinkChance(shown.ticks)) {
        shown.blinking = { start: now, frame: 0 };
        return true;
      }
    }
    return false;
  }

  canvas.addEventListener('pointerdown', event => {
    dragging = { x: event.clientX, y: event.clientY };
    canvas.setPointerCapture(event.pointerId);
  });
  canvas.addEventListener('pointermove', event => {
    if (!dragging) return;
    turn((event.clientX - dragging.x) * 0.01, (event.clientY - dragging.y) * 0.006);
    dragging = { x: event.clientX, y: event.clientY };
  });
  canvas.addEventListener('pointerup', () => { dragging = null; });
  canvas.addEventListener('pointercancel', () => { dragging = null; });
  canvas.addEventListener('wheel', event => {
    event.preventDefault();
    view.distance = Math.max(view.min, Math.min(view.max, view.distance * Math.exp(event.deltaY * 0.001)));
  }, { passive: false });
  canvas.addEventListener('keydown', event => {
    const step = { ArrowLeft: [-0.2, 0], ArrowRight: [0.2, 0], ArrowUp: [0, -0.1], ArrowDown: [0, 0.1] }[event.key];
    if (!step) return;
    event.preventDefault();
    turn(...step);
  });
  canvas.addEventListener('dblclick', () => Object.assign(view, VIEW, { distance: view.home }));

  function resize() {
    const { clientWidth: width, clientHeight: height } = canvas.parentElement;
    if (!width || !height) return;
    renderer.setSize(width, height, false);
    camera.aspect = width / height;
    camera.updateProjectionMatrix();
    redraw();  // a new size clears the canvas, even while the model holds still
  }
  const observer = new ResizeObserver(resize);
  observer.observe(canvas.parentElement);

  let paused = false, running = false, started = 0, frame = 0, lastDraw = -Infinity, lastActive = performance.now(), background = document.hidden, redrawQueued = false;
  const listening = new AbortController();
  const rate = () => (shown?.particles ? PARTICLE_RATE : shown?.clip?.fps || 30);
  const clipRate = () => shown?.clip?.fps || 30;
  const draw = now => {
    const { clip } = shown || {};
    place();
    const blinked = stepBlink(now);
    if (clip && !paused) frame = Math.floor(((now - started) / 1000 * clip.fps) % clip.frames + clip.frames) % clip.frames;
    if (shown && (clip || blinked || !shown.posed)) showFrame(frame);
    if (shown?.particles) {
      if (clip && frame !== shown.keyFrame) {
        playKeys(shown.keyFrame, frame);
        shown.keyFrame = frame;
      }
      stepParticles(now, paused);
    }
    if (clip && ground.visible) ground.position.z = -(((paused ? frame : (now - started) / 1000 * clip.fps) * shown.ground.speed) % shown.ground.step);
    if (clip && onFrame) onFrame(frame, clip.frames);
    renderer.render(scene, camera);
    lastDraw = now;
  };
  function tick(now) {
    if (!running) return;
    if (background || now - lastActive > IDLE_MS) { running = false; return; }
    if (dragging || now - lastDraw >= 1000 / rate() - 2) draw(now);
    requestAnimationFrame(tick);
  }
  function wake() {
    if (portrait) return;
    lastActive = performance.now();
    if (running || background || disposed) return;
    running = true;
    started = performance.now() - frame / clipRate() * 1000;
    requestAnimationFrame(tick);
  }
  // One frame for a change made while the model holds still.
  function redraw() {
    if (portrait) return;
    wake();
    if (running || redrawQueued || disposed) return;
    redrawQueued = true;
    requestAnimationFrame(now => {
      redrawQueued = false;
      if (!disposed) { started = now - frame / clipRate() * 1000; draw(now); }
    });
  }
  for (const type of ['pointerdown', 'pointermove', 'wheel', 'keydown', 'dblclick']) canvas.addEventListener(type, wake, { passive: true });
  window.addEventListener('blur', () => { background = true; }, { signal: listening.signal });
  window.addEventListener('focus', () => { background = false; wake(); }, { signal: listening.signal });
  document.addEventListener('visibilitychange', () => { background = document.hidden; wake(); }, { signal: listening.signal });
  resize();

  return {
    setModel, setClip,
    // Holds the motion at its frame (true), or plays it on from there.
    setPaused(on) {
      paused = Boolean(on);
      started = performance.now() - frame / clipRate() * 1000;
      redraw();
    },
    // Shows one frame of the motion (and plays on from it, unless paused).
    setFrame(index) {
      const frames = shown?.clip?.frames || 1;
      frame = Math.max(0, Math.min(frames - 1, Math.round(index)));
      started = performance.now() - frame / clipRate() * 1000;
      if (shown) shown.posed = false;
      redraw();
    },
    // New texels for one of the shown model's textures (one made from `rgba`, at the same size), for a page that
    // repaints them; drawn at once, even while the model holds still.
    setTexels(index, rgba) {
      const texture = shown?.textures[index];
      if (!texture?.image?.data || texture.image.data.length !== rgba.length) return;
      texture.image.data.set(rgba);
      texture.needsUpdate = true;
      redraw();
    },
    // One still picture of the model as it stands, `size` pixels square, as a PNG data URL (or null with none shown):
    // turned to `yaw` and seen from `pitch` (the turntable's), `zoom` times its framed distance, with the camera looking
    // `lift` of its size above its middle (a close-up of the head). The view goes back as it was. For pictures made
    // from a model (the Substitute doll's icons: doll-icons.js).
    snapshot({ size = 128, yaw = VIEW.yaw, pitch = VIEW.pitch, zoom = 1, lift = 0 } = {}) {
      if (!shown) return null;
      const before = { ...view }, aspect = camera.aspect;
      renderer.setPixelRatio(1);
      renderer.setSize(size, size, false);
      camera.aspect = 1;
      camera.updateProjectionMatrix();
      Object.assign(view, { yaw, pitch, distance: view.home * zoom });
      turntable.position.y = -lift * shown.radius;
      place();
      showFrame(frame);
      renderer.render(scene, camera);
      const png = canvas.toDataURL('image/png');
      turntable.position.y = 0;
      Object.assign(view, before);
      camera.aspect = aspect;
      camera.updateProjectionMatrix();
      return png;
    },

    // The shown model drawn now, as a PNG data URL with a clear background (a portrait viewer's picture), or null with
    // none shown. The game's opaque materials write whatever alpha they work out, often none, so the canvas's own alpha
    // isn't what's covered: it's drawn over black and over white, and what the model lets through of each says that.
    portraitPicture() {
      if (!shown || disposed) return null;
      place();
      showFrame(frame);
      const gl = renderer.getContext(), width = gl.drawingBufferWidth, height = gl.drawingBufferHeight;
      const drawnOver = color => {
        renderer.setClearColor(color, 1);
        renderer.render(scene, camera);
        const pixels = new Uint8Array(width * height * 4);
        gl.readPixels(0, 0, width, height, gl.RGBA, gl.UNSIGNED_BYTE, pixels);
        return pixels;
      };
      // (a model's first frame can be drawn before all of its textures are in, so that one isn't used)
      drawnOver(0x000000);
      const black = drawnOver(0x000000), white = drawnOver(0xffffff);
      renderer.setClearColor(0x000000, 0);
      const picture = document.createElement('canvas');
      picture.width = width;
      picture.height = height;
      const context = picture.getContext('2d'), image = context.createImageData(width, height);
      for (let y = 0; y < height; y++) {
        for (let x = 0; x < width; x++) {
          const from = ((height - 1 - y) * width + x) * 4, to = (y * width + x) * 4;   // (read from the bottom row up)
          const through = Math.max(white[from] - black[from], white[from + 1] - black[from + 1], white[from + 2] - black[from + 2], 0);
          const alpha = 255 - through;
          if (!alpha) continue;
          for (let c = 0; c < 3; c++) image.data[to + c] = Math.min(255, Math.round(black[from + c] * 255 / alpha));
          image.data[to + 3] = alpha;
        }
      }
      context.putImageData(image, 0, 0);
      return picture.toDataURL('image/png');
    },
    // Frees every GPU resource and the WebGL context itself.
    dispose() {
      disposed = true;
      running = false;
      listening.abort();
      observer.disconnect();
      clearModel();
      ground.geometry.dispose();
      ground.material.dispose();
      renderer.dispose();
      renderer.forceContextLoss();
    },
  };
}


// Shared by the interactive viewer and the Game Corner symbol renderer.
export function buildModel(data, turntable, lighting, shiny = null) {
  // An HD pack's image when it has one (decoded in showModel), else the disc's own; both top row first
  const textures = data.textures.map(createTexture);
  // A material's shader depends on its mesh too (vertex colours, bump vectors): one for each kind it's used with
  const materials = data.materials.map(() => []), variants = new Map();
  const materialFor = shape => {
    const key = `${shape.material}:${shape.color ? 1 : 0}:${shape.binormal ? 1 : 0}:${shape.doubleSided ? 1 : 0}:${shape.farSide ? 1 : 0}`;
    if (!variants.has(key)) {
      const source = data.materials[shape.material], material = createMaterial(source, textures, lighting, { shape, shiny });
      source.layers.forEach((layer, i) => { if (material.uniforms[`xform${i}`]) placeTexture(material.uniforms[`xform${i}`].value, layer, layer.translate[0], layer.translate[1], layer.scale[0], layer.scale[1]); });
      materials[shape.material].push(material);
      variants.set(key, material);
    }
    return variants.get(key);
  };
  const makeMesh = (shape, index) => {
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute('position', new THREE.BufferAttribute(new Float32Array(shape.position.length), 3).setUsage(THREE.DynamicDrawUsage));
    geometry.setAttribute('normal', new THREE.BufferAttribute(new Float32Array(shape.normal.length), 3).setUsage(THREE.DynamicDrawUsage));
    for (const [source, uv] of Object.entries(shape.uv)) geometry.setAttribute(`hsdUv${source}`, new THREE.BufferAttribute(uv, 2));
    if (shape.color) geometry.setAttribute('hsdColor', new THREE.BufferAttribute(shape.color, 4));
    if (shape.binormal) {
      geometry.setAttribute('hsdBinormal', new THREE.BufferAttribute(new Float32Array(shape.binormal.length), 3).setUsage(THREE.DynamicDrawUsage));
      geometry.setAttribute('hsdTangent', new THREE.BufferAttribute(new Float32Array(shape.tangent.length), 3).setUsage(THREE.DynamicDrawUsage));
    }
    geometry.setIndex(new THREE.BufferAttribute(shape.index, 1));
    const mesh = new THREE.Mesh(geometry, materialFor(shape));
    mesh.frustumCulled = false;
    // The game's passes in its order (HSD_JObjDispAll): solid parts, then cut-out and see-through ones that write
    // the depth, then those that don't (RENDER_XLU | RENDER_NO_ZUPDATE). Sorted only by distance, Gastly's gas was
    // drawn over the puffs around it. In each pass the parts go in the model's order, as the game draws them, not
    // nearest last: sorted by distance, Venomoth's pupils showed through the pale shell the game draws over them.
    const source = data.materials[shape.material];
    mesh.renderOrder = (!source.xlu ? 0 : source.zUpdate ? 1 : 2) * 0x10000 + index;
    turntable.add(mesh);
    return { shape, mesh, geometry };
  };
  const rig = createRig(data, makeMesh);
  return { rig, textures, materials };
}
