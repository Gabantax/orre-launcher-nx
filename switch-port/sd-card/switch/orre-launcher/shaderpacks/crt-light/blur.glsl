// PASS1 blurred: eight reads around the place, each between four pixels, so the GPU's filter does most of the work.
vec4 pass(vec2 uv) {
  vec2 d = SIZE.zw;
  vec3 c = texture(PASS1, uv + d * vec2(-1.5, -0.5)).rgb + texture(PASS1, uv + d * vec2(0.5, -1.5)).rgb
         + texture(PASS1, uv + d * vec2(1.5, 0.5)).rgb + texture(PASS1, uv + d * vec2(-0.5, 1.5)).rgb;
  vec3 f = texture(PASS1, uv + d * vec2(-3.5, 1.5)).rgb + texture(PASS1, uv + d * vec2(3.5, -1.5)).rgb
         + texture(PASS1, uv + d * vec2(1.5, 3.5)).rgb + texture(PASS1, uv + d * vec2(-1.5, -3.5)).rgb;
  return vec4(c * 0.16 + f * 0.09, 1.0);
}
