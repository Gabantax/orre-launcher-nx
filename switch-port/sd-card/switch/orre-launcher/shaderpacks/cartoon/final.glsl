// Cartoon
vec3 shade(vec2 uv, vec3 color) {
  // outlines: where the picture changes from one side of this place to the other
  vec2 d = IMAGE_SIZE.zw;
  vec3 n1 = image(uv + vec2(-d.x, -d.y)), n2 = image(uv + vec2(d.x, d.y));
  vec3 n3 = image(uv + vec2(d.x, -d.y)), n4 = image(uv + vec2(-d.x, d.y));
  vec3 a = n1 - n2, b = n3 - n4;
  float edge = sqrt(dot(a, a) + dot(b, b));
  // the ink goes on the darker side of a change only: white letters stay white and get a dark border
  float l = max(luma(color), 0.001);
  float lightest = max(max(luma(n1), luma(n2)), max(luma(n3), luma(n4)));
  float darker = smoothstep(0.04, 0.20, lightest - l);
  float ink = smoothstep(0.18, 0.50, edge) * darker * INK * 0.01;
  // flat colours: the brightness in steps with soft borders, the hue as it is
  float s = l * STEPS;
  float flatL = (floor(s) + smoothstep(0.15, 0.85, fract(s))) / STEPS;
  vec3 c = color * mix(1.0, flatL / l, FLAT * 0.01);
  c = mix(vec3(luma(c)), c, 1.0 + COLOUR * 0.01);
  return c * (1.0 - ink);
}
