// CRT light: Old TV's colours and glow, without its lines, curve and dark edges
vec3 shade(vec2 uv, vec3 color) {
  vec3 c = color;
  // what Old TV's scan lines do to the picture on average: dark places get deeper, light ones stay as they are
  c *= 1.0 - DEPTH * 0.01 * 0.5 * (0.75 - 0.45 * luma(c));
  c *= 1.0 + 0.20 * DEPTH * 0.01;
  return c + texture(PASS2, uv).rgb * GLOW * 0.01;
}
