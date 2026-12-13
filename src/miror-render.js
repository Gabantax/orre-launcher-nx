// A still of the first idle pose, using the same disc materials and lights as the model viewer.
import * as THREE from '../node_modules/three/build/three.module.js';
import { buildModel, AMBIENT_LIGHT, SCENE_LIGHTS } from './model-viewer.js';
import { createLighting } from './hsd-material.js';

// Mesh order in the games' battle models. Some meshes share triangles with the
// jacket, neck or shoes. Keep only whole triangles above the cut in the posed model.
const HEADS = {
  colosseum: { meshes: [1, 2, 4, 6, 12], cuts: { 1: 18, 4: 17.67 }, pitch: -0.105, roll: 0, face: [0, 18.6, 2.1] },
  xd: { meshes: [1, 4, 7, 8, 9, 10, 11, 12, 13, 14], cuts: { 4: 18.05, 8: 18.3 }, pitch: -0.16, roll: -0.102, face: [-0.42, 19.05, 1.8] }
};

function frameHead(scene, rig, head) {
  scene.rotation.set(head.pitch, 0, head.roll);
  scene.updateMatrixWorld(true);
  const origin = new THREE.Vector3(...head.face).applyMatrix4(scene.matrixWorld);
  origin.z += 11;
  const bounds = new THREE.Box3(), p = new THREE.Vector3();
  for (const [i, { mesh, geometry }] of rig.meshes.entries()) {
    mesh.visible = head.meshes.includes(i);
    if (!mesh.visible) continue;
    const position = geometry.attributes.position, cut = head.cuts[i];
    if (cut !== undefined) {
      const indices = geometry.index.array, kept = [];
      for (let j = 0; j < indices.length; j += 3) {
        // XD mesh 4 also contains a separate collar just under the chin.
        if (head === HEADS.xd && i === 4 && j >= 420 && j < 522) continue;
        const triangle = indices.subarray(j, j + 3);
        if (triangle.every(index => position.getY(index) >= cut)) kept.push(...triangle);
      }
      geometry.setIndex(kept);
    }
    // Fit the head, including the earrings, to a square on the camera's near plane.
    for (const index of geometry.index.array) {
      p.fromBufferAttribute(position, index).applyMatrix4(mesh.matrixWorld).sub(origin);
      bounds.expandByPoint(p.multiplyScalar(-1 / p.z));
    }
  }
  const center = bounds.getCenter(new THREE.Vector3()), size = bounds.getSize(new THREE.Vector3());
  const r = Math.max(size.x, size.y) * 0.522;
  const camera = new THREE.PerspectiveCamera(50, 1, 1, 100);
  camera.position.copy(origin);
  camera.projectionMatrix.makePerspective(center.x - r, center.x + r, center.y + r, center.y - r, 1, 100);
  return camera;
}

function draw({ game, model, pose }) {
  const scene = new THREE.Scene(), lighting = createLighting();
  lighting.ambientLight.value.setRGB(...AMBIENT_LIGHT);
  SCENE_LIGHTS.forEach(({ direction, color }, i) => {
    lighting.lightDir.value[i].set(...direction).normalize();
    lighting.lightColor.value[i].setRGB(...color);
  });
  const { rig } = buildModel(model, scene, lighting);
  rig.pose(pose, new THREE.Matrix4());
  const camera = frameHead(scene, rig, HEADS[game]);
  const renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true });
  try {
    renderer.setSize(512, 512, false);
    renderer.render(scene, camera);
    // Downsample before reading back so the hair and glasses stay smooth at payout-table size.
    const canvas = document.createElement('canvas');
    const out = new Uint8Array(4 * (128 * 128 + 32 * 32));
    let offset = 0;
    for (const side of [128, 32]) {
      canvas.width = canvas.height = side;
      const ctx = canvas.getContext('2d', { willReadFrequently: true });
      ctx.imageSmoothingQuality = 'high';
      ctx.drawImage(renderer.domElement, 0, 0, side, side);
      const { data } = ctx.getImageData(0, 0, side, side);
      out.set(data, offset);
      offset += data.length;
    }
    return out;
  } finally {
    renderer.dispose();
    renderer.forceContextLoss();
  }
}

try {
  window.portrait.finish(draw(await window.portrait.model()));
} catch (error) {
  window.portrait.finish(null, error.message);
}
