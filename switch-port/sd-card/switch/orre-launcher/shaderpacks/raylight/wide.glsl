// The light far around a place, first half: along a slant ...
vec4 pass(vec2 uv) {
  vec2 d = SIZE.zw * vec2(1.0, 0.6);
  vec3 c = texture(PASS2, uv).rgb * 0.16;
  c += (texture(PASS2, uv + d * 2.0).rgb + texture(PASS2, uv - d * 2.0).rgb) * 0.16;
  c += (texture(PASS2, uv + d * 5.0).rgb + texture(PASS2, uv - d * 5.0).rgb) * 0.14;
  c += (texture(PASS2, uv + d * 8.5).rgb + texture(PASS2, uv - d * 8.5).rgb) * 0.12;
  return vec4(c, 1.0);
}
