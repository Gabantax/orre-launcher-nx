// Old TV
vec3 shade(vec2 uv, vec3 color) {
  // the glass: the picture bulges a little, and outside of it is black
  vec2 m = uv - 0.5;
  vec2 at = uv + CURVE * m * (m.yx * m.yx) * 0.14;
  vec3 c = CURVE > 0.5 ? image(at) : color;
  // scan lines: 240 of them. A light line is thicker than a dark one, as the tube's beam was
  float wave = 0.5 + 0.5 * cos(at.y * 240.0 * 6.2831853);
  float dark = LINES * 0.01 * (0.75 - 0.45 * luma(c));
  c *= 1.0 - dark * wave;
  c *= 1.0 + 0.20 * LINES * 0.01;  // what the lines take from the brightness
  c += texture(PASS2, at).rgb * GLOW * 0.01;
  vec2 e = 4.0 * at * (1.0 - at);  // 0 at the edges, 1 in the middle
  c *= mix(1.0, pow(max(e.x * e.y, 0.0), 0.25), CORNER * 0.01);
  vec2 inside = step(vec2(0.0), at) * step(at, vec2(1.0));
  return c * inside.x * inside.y;
}
