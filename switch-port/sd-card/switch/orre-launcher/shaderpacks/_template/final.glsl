// uv: the place on the picture, 0,0 top left to 1,1 bottom right. color: the game's picture there.
vec3 shade(vec2 uv, vec3 color) {
  vec3 warm = color * vec3(1.10, 1.00, 0.85);
  return mix(color, warm, WARMTH * 0.01);
}
