// ... and the second half: across it. The two together reach around evenly.
vec4 pass(vec2 uv) {
  vec2 d = SIZE.zw * vec2(-0.6, 1.0);
  vec3 c = texture(PASS3, uv).rgb * 0.16;
  c += (texture(PASS3, uv + d * 2.0).rgb + texture(PASS3, uv - d * 2.0).rgb) * 0.16;
  c += (texture(PASS3, uv + d * 5.0).rgb + texture(PASS3, uv - d * 5.0).rgb) * 0.14;
  c += (texture(PASS3, uv + d * 8.5).rgb + texture(PASS3, uv - d * 8.5).rgb) * 0.12;
  return vec4(c, 1.0);
}
