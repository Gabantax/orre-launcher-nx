'use strict';

// Bilinear sampling at pixel centres, weighted by alpha so transparent borders
// cannot bleed their RGB into the character. Keep the existing area filter for reductions.
function enlarge(image, width, height) {
  const { width: w, height: h, rgba: src } = image;
  const rgba = Buffer.alloc(width * height * 4);
  for (let y = 0; y < height; y++) {
    const sy = Math.max(0, (y + 0.5) * h / height - 0.5), iy = Math.floor(sy), fy = sy - iy;
    for (let x = 0; x < width; x++) {
      const sx = Math.max(0, (x + 0.5) * w / width - 0.5), ix = Math.floor(sx), fx = sx - ix;
      const a = (iy * w + ix) * 4, b = ix + 1 < w ? a + 4 : a;
      const c = iy + 1 < h ? a + w * 4 : a, d = c + b - a;
      const wa = src[a + 3] * (1 - fx) * (1 - fy), wb = src[b + 3] * fx * (1 - fy);
      const wc = src[c + 3] * (1 - fx) * fy, wd = src[d + 3] * fx * fy;
      const alpha = wa + wb + wc + wd, pos = (y * width + x) * 4;
      if (alpha < 0.5) continue;
      for (let k = 0; k < 3; k++)
        rgba[pos + k] = Math.round((src[a+k]*wa + src[b+k]*wb + src[c+k]*wc + src[d+k]*wd) / alpha);
      rgba[pos + 3] = Math.round(alpha);
    }
  }
  return { width, height, rgba };
}

// Match host/xd/packs.c dance_entry_of exactly for Dolphin texture lookup.
// Draw the HD frames from the original uncropped PNG, before palette reduction.
function danceSprites(icon, source, scale, render) {
  const { width: w, height: h } = icon, left = Math.floor((64 - w) / 2);
  const top = frame => frame * 64 + 64 - h - (h + frame <= 64 ? frame : 0);
  return icon.images.flatMap((entry, i) => {
    if (!entry) return [];
    const data = Buffer.alloc(64 * 192), palette = Buffer.alloc(512);
    entry.palette.forEach((value, index) => palette.writeUInt16BE(value, index * 2));
    for (let frame = 0; frame < 3; frame++) {
      for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
        const X = left + x, Y = top(frame) + y;
        data[((Y >> 2) * 8 + (X >> 3)) * 32 + (Y & 3) * 8 + (X & 7)] = entry.indexes[y * w + x];
      }
    }
    const png = source.files[i];
    const image = () => {
      const full = render(png, source.width * scale, source.height * scale);
      const width = 64 * scale, height = 192 * scale, rgba = Buffer.alloc(width * height * 4);
      for (let frame = 0; frame < 3; frame++) for (let y = 0; y < h * scale; y++) {
        const from = ((source.top * scale + y) * full.width + source.left * scale) * 4;
        const to = ((top(frame) * scale + y) * width + left * scale) * 4;
        full.rgba.copy(rgba, to, from, from + w * scale * 4);
      }
      return { width, height, rgba };
    };
    return [{ kind: 'dance', width: 64, height: 192, data, palette, scale, image, png }];
  });
}

// A one-native-pixel black keyline. Work on each square separately so XD's
// three stacked animation frames cannot exchange pixels at their boundaries.
function outlineBox({ width, height, rgba }) {
  const side = width, radius = side / 64, border = Math.ceil(radius) + 1;
  const out = Buffer.alloc(rgba.length);
  const distance = new Float32Array(side * side);
  for (let top = 0; top < height; top += side) {
    // Reserve a narrow margin for feet, ears and tails touching the frame edge.
    const start = top * side * 4;
    const inner = side - 2 * border;
    const frame = enlarge({ width: side, height: side, rgba: rgba.subarray(start, start + side * side * 4) }, inner, inner);
    for (let y = 0; y < inner; y++) {
      frame.rgba.copy(out, start + ((y + border) * side + border) * 4, y * inner * 4, (y + 1) * inner * 4);
    }
    // Two chamfer passes from the opaque silhouette, with fractional edge coverage.
    for (let i = 0; i < distance.length; i++) {
      const alpha = out[start + 4 * i + 3];
      distance[i] = alpha >= 32 ? 1 - alpha / 255 : side;
    }
    for (const step of [1, -1]) {
      for (let y = step > 0 ? 1 : side - 2; y > 0 && y < side - 1; y += step) {
        for (let x = step > 0 ? 1 : side - 2; x > 0 && x < side - 1; x += step) {
          const i = y * side + x, prev = i - step * side;
          distance[i] = Math.min(distance[i], distance[i-step] + 1, distance[prev] + 1,
            distance[prev-1] + Math.SQRT2, distance[prev+1] + Math.SQRT2);
        }
      }
    }
    for (let i = 0; i < distance.length; i++) {
      const pos = start + i * 4, a = out[pos + 3];
      const coverage = Math.min(1, Math.max(0, radius + 0.5 - distance[i]));
      const alpha = Math.round(a + (255 - a) * coverage);
      if (alpha === a) continue;
      for (let c = 0; c < 3; c++) out[pos + c] = Math.round(out[pos + c] * a / alpha);
      out[pos + 3] = alpha;
    }
  }
  return { width, height, rgba: out };
}

module.exports = { enlarge, danceSprites, outlineBox };
