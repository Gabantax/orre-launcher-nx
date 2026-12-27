// The mirror and the shadows laid on the 3D picture. xyz is added to it, w is how much of the picture stays.
vec4 world(vec2 uv) {
  vec2 d = SIZE.zw * 2.5;
  vec4 m = 0.25 * (texture(PASS2, uv + d * vec2(0.5, 1.0)) + texture(PASS2, uv + d * vec2(-0.5, -1.0))
                 + texture(PASS2, uv + d * vec2(-1.0, 0.5)) + texture(PASS2, uv + d * vec2(1.0, -0.5)));
  float s = 0.25 * (texture(PASS3, uv + d * vec2(0.5, 1.0)).r + texture(PASS3, uv + d * vec2(-0.5, -1.0)).r
                  + texture(PASS3, uv + d * vec2(-1.0, 0.5)).r + texture(PASS3, uv + d * vec2(1.0, -0.5)).r);
  // only the floor itself, sharp at the feet
  float floorHere = smoothstep(0.85, 0.95, dot(normalAt(uv), UP));
  m *= floorHere * MIRROR * 0.01;
  float stay = (1.0 - m.a) * mix(1.0, s, CONTACT * 0.01);
  return vec4(m.rgb * s, stay);
}
