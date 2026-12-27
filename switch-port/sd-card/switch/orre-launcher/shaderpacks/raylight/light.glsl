// The picture as light, small. Squared: light adds up as the eye gets it, not as it is stored.
vec4 pass(vec2 uv) {
  vec3 c = imageSmooth(uv);
  return vec4(c * c, 1.0);
}
