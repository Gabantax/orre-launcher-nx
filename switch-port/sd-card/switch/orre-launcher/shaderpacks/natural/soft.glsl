// The mirror made soft, more up and down than sideways, as on a polished floor and not on water.
vec4 pass(vec2 uv) {
  float away = distanceAt(uv);
  vec4 sum = vec4(0.0);
  float n = 0.0;
  for (int y = -3; y <= 3; y++)
    for (int x = -1; x <= 1; x++) {
      vec2 o = vec2(float(x) + 0.5 * float(y & 1), float(y)) * vec2(2.0, 2.0) * SIZE.zw;
      float w = exp(-0.18 * float(y * y) - 0.5 * float(x * x));
      w *= 1.0 - smoothstep(0.05, 0.15, abs(distanceAt(uv + o) - away) / away);  // not across an outline
      sum += w * texture(PASS1, uv + o);
      n += w;
    }
  sum /= max(n, 0.001);
  // rough ground (grass, gravel) scatters the light. Looked at over a wide patch, so it holds still
  float rough = 0.0, light = 0.0;
  for (int i = 0; i < 12; i++) {
    float a = float(i) * 2.4, r = sqrt((float(i) + 0.5) / 12.0);
    vec2 p = uv + vec2(cos(a), sin(a) * 1.4) * 0.035 * r;
    float l = luma(image(p)), m = luma(image(p + IMAGE_SIZE.zw * vec2(3.0, 2.0)));
    rough += abs(l - m);
    light += l;
  }
  rough /= light + 0.6;
  // through the floor's own colour: a sheen on it, not water over it
  sum.rgb *= 0.35 + 0.9 * imageSmooth(uv);
  return sum * (1.0 - 0.9 * smoothstep(0.08, 0.24, rough));
}
