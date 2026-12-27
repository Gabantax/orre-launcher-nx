// Old cartoon
float chance(vec2 p) {  // 0..1, another one for each place
  vec3 q = fract(vec3(p.xyx) * 0.1031);
  q += dot(q, q.yzx + 33.33);
  return fract((q.x + q.y) * q.z);
}
vec3 shade(vec2 uv, vec3 color) {
  // the film of the time saw blue as light and red as dark
  vec3 see = vec3(0.24, 0.54, 0.22);
  vec2 d = IMAGE_SIZE.zw;
  float n1 = dot(image(uv - d), see), n2 = dot(image(uv + d), see);
  float n3 = dot(image(uv + vec2(d.x, -d.y)), see), n4 = dot(image(uv + vec2(-d.x, d.y)), see);
  float here = dot(color, see), l = here;
  // painted cels: small differences go, and the greys gather around a few soft tones
  float mean = 0.25 * (n1 + n2 + n3 + n4);
  l = mix(l, mean, (1.0 - smoothstep(0.03, 0.12, abs(l - mean))) * TONES * 0.008);
  l = mix(l, sqrt(l), 0.45);  // light greys, as painted ...
  l = mix(l, l * l * (3.0 - 2.0 * l), 0.75);  // ... and strong blacks beside them
  float s = l * 6.0;
  l = mix(l, (floor(s) + smoothstep(0.1, 0.9, fract(s))) / 6.0, TONES * 0.007);
  // ink on the dark side of an outline, so white letters stay white
  float edge = abs(n1 - n2) + abs(n3 - n4), lightest = max(max(n1, n2), max(n3, n4));
  l *= 1.0 - smoothstep(0.12, 0.40, edge) * smoothstep(0.08, 0.25, lightest - here) * INK * 0.011;
  // black is not quite black on a film shown on a wall, white not quite white
  l = 0.035 + l * 0.93;
  // wear, a new picture twelve times a second: grain, a lamp that is never quite even, now and then a scratch and dust
  float wear = FILM * 0.01, shot = floor(mod(TIME, 600.0) * 12.0);
  l += (chance(floor(gl_FragCoord.xy * 0.5) + shot * 7.0) - 0.5) * 0.16 * wear * (0.4 + l * (1.0 - l) * 2.4);
  l *= 1.0 + (chance(vec2(shot, 3.0)) - 0.5) * 0.06 * wear;
  float some = floor(shot / 5.0);
  float line = abs(uv.x - chance(vec2(some, 11.0)) - 0.002 * sin(uv.y * 5.0 + shot)) * IMAGE_SIZE.x;
  l += (1.0 - smoothstep(0.4, 1.4, line)) * step(0.6, chance(vec2(some, 17.0))) * 0.30 * wear;
  vec2 spot = (uv - vec2(chance(vec2(shot, 23.0)), chance(vec2(shot, 29.0)))) * vec2(1.78, 1.0);
  l *= 1.0 - (1.0 - smoothstep(0.002, 0.005, length(spot * vec2(1.0, 0.6)))) * step(0.7, chance(vec2(shot, 31.0))) * wear * 1.6;
  // the projector's light falls off towards the corners
  vec2 m = uv - 0.5;
  l *= 1.0 - smoothstep(0.10, 0.55, dot(m, m)) * CORNER * 0.013;
  return clamp(l, 0.0, 1.0) * mix(vec3(1.0), vec3(1.08, 0.98, 0.80), SEPIA * 0.01);
}
