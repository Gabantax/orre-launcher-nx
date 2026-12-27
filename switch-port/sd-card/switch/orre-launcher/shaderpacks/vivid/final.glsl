// Vivid colours. "color" is the picture at this place; what shade() gives back goes to the screen.
vec3 shade(vec2 uv, vec3 color) {
  // darker middle tones: the games were painted for tube TVs, which showed them darker than today's screens
  vec3 c = pow(color, vec3(1.0 + 0.45 * SHADOWS * 0.01));
  // an S curve: dark gets darker, light gets lighter, black and white stay
  c = mix(c, c * c * (3.0 - 2.0 * c), 0.6 * CONTRAST * 0.01);
  // colour: pale places gain more than strong ones, so nothing glares
  float high = max(c.r, max(c.g, c.b)), low = min(c.r, min(c.g, c.b));
  float amount = COLOUR * 0.01 * (1.2 - (high - low));
  return mix(vec3(luma(c)), c, 1.0 + amount);
}
