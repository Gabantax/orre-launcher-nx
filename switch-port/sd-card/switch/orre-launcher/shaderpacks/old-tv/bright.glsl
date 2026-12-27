// The picture's light parts, small. A pass gives back a vec4.
vec4 pass(vec2 uv) {
  vec3 c = imageSmooth(uv);
  return vec4(c * smoothstep(0.25, 0.9, luma(c)), 1.0);
}
