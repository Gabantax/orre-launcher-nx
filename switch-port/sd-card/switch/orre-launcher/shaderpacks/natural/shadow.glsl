// Shadows where things meet: how much of what is close around a place stands before it.
vec4 pass(vec2 uv) {
  float away = distanceAt(uv);
  if (away > 800.0) return vec4(1.0);  // (far off the distances are too coarse for this: stripes in the sky)
  vec3 place = placeOf(uv, away), n = normalAt(uv);
  vec2 r = vec2(0.02, 0.035);
  float dark = 0.0;
  for (int i = 0; i < 8; i++) {
    float a = float(i) * 2.4, k = sqrt((float(i) + 0.7) / 8.0);
    vec3 to = placeAt(uv + vec2(cos(a), sin(a)) * r * k) - place;
    float far = length(to) / away;
    dark += max(dot(to, n) / (length(to) + 0.001) - 0.15, 0.0) * (1.0 - smoothstep(0.02, 0.06, far));
  }
  return vec4(1.0 - min(dark * 0.25, 1.0) * (1.0 - smoothstep(350.0, 800.0, away)));
}
