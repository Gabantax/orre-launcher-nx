// Ray tracing look
vec3 shade(vec2 uv, vec3 color) {
  vec3 c = color * color;  // as light
  vec3 near = texture(PASS2, uv).rgb, wide = texture(PASS4, uv).rgb;
  float here = luma(c), about = luma(wide);
  // where things meet it gets darker: places darker than what is close around them
  float hidden = clamp((luma(near) - here) / (luma(near) + 0.04), 0.0, 1.0);
  c *= 1.0 - hidden * SHADOW * 0.013;
  // light that comes back from what is around has its colour
  vec3 tint = min((wide + 0.02) / (about + 0.02), 1.6);
  c *= mix(vec3(1.0), 0.5 + 0.5 * tint, BOUNCE * 0.008);
  c += wide * (0.10 + c) * BOUNCE * 0.0016;
  // the lamps: what is lighter than its surroundings gets more light, and glows
  c *= 1.0 + LIGHT * 0.01 * 1.1 * smoothstep(0.0, 0.5, here - 0.7 * about);
  vec3 lamp = near * smoothstep(0.35, 0.9, luma(near));
  c += lamp * LIGHT * 0.006;
  // shine: the light from above seen again below, as on a polished floor
  vec3 above = texture(PASS2, uv - vec2(0.0, 0.07)).rgb + texture(PASS2, uv - vec2(0.0, 0.13)).rgb * 0.6;
  c += max(above - 0.45, 0.0) * smoothstep(0.02, 0.30, here) * SHINE * 0.004;
  c = max(mix(vec3(luma(c)), c, 1.0 + COLOUR * 0.01), 0.0);
  // a camera's film: deeper darks, and bright light that runs out softly in place of a hard white. Worked out on the
  // brightness, so colours keep their hue; only what is too bright for the screen goes towards white
  float l = luma(c) + 0.0001;
  float film = l * (l + 0.045) / (l + 0.095);
  film = film < 0.45 ? film : 0.45 + 0.55 * (1.0 - exp((0.45 - film) * 1.8));
  c *= film / l;
  vec3 over = max(c - 1.0, 0.0);
  c += luma(over);
  return sqrt(clamp(c, 0.0, 1.0));
}
