// Natural look: the tube's light of CRT light, and finer surfaces
vec3 shade(vec2 uv, vec3 color) {
  float l = luma(color);
  // what differs from the pixels beside it stands out more. Strong edges (letters, outlines) are held back, or they
  // would get a bright rim. Brightness only: all three colours by the same factor, so none turns into another
  vec2 d = IMAGE_SIZE.zw;
  float fine = l - 0.25 * luma(image(uv + d * vec2(1.0, 0.5)) + image(uv + d * vec2(-1.0, -0.5))
                             + image(uv + d * vec2(-0.5, 1.0)) + image(uv + d * vec2(0.5, -1.0)));
  float more = DETAIL * 0.018 * fine / (1.0 + 14.0 * abs(fine));
  vec3 c = color * clamp(1.0 + more / (l + 0.02), 0.6, 1.5);
  // dark places get deeper, light ones stay as they are
  c *= (1.0 - DEPTH * 0.005 * (0.75 - 0.45 * luma(c))) * (1.0 + 0.002 * DEPTH);
  return c + texture(PASS5, uv).rgb * GLOW * 0.01;
}
