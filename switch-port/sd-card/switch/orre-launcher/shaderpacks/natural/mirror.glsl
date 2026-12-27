// What the floors mirror: colour, and in the fourth channel how much of it. A ray goes from the camera to the floor and
// on from there; where it goes behind something the picture shows, that is what the floor mirrors. Nothing here switches
// from one pixel to the next: each limit fades, or the mirror would flicker as soon as the camera moves.
vec4 pass(vec2 uv) {
  float away = distanceAt(uv);
  if (away > 3000.0) return vec4(0.0);
  float flat_ = smoothstep(0.85, 0.95, dot(normalAt(uv), UP));
  if (flat_ == 0.0) return vec4(0.0);
  vec3 place = placeOf(uv, away);
  vec3 look = place / length(place);
  vec3 ray = reflect(look, UP);
  // 24 steps, each longer than the one before
  float reach = away * 0.008, last = 0.0, hit = 0.0;
  for (int i = 0; i < 24; i++) {
    vec3 p = place + ray * reach;
    if (p.z > -1.0) break;
    vec2 at = uvOf(p);
    if (at.x < 0.0 || at.x > 1.0 || at.y < 0.0 || at.y > 1.0) break;
    float behind = -p.z - distanceAt(at);
    // (further behind than this step went: it passed behind something thin, and goes on)
    if (behind > 0.0 && behind < (reach - last) + away * 0.03) { hit = reach; break; }
    last = reach;
    reach = reach * 1.12 + away * 0.004;
  }
  if (hit == 0.0) return vec4(0.0);
  for (int i = 0; i < 5; i++) {  // closer
    float mid = 0.5 * (last + hit);
    vec3 p = place + ray * mid;
    if (-p.z > distanceAt(uvOf(p))) hit = mid; else last = mid;
  }
  vec3 there = place + ray * hit;
  vec2 at = uvOf(there);
  float gap = abs(-there.z - distanceAt(at)) / away;  // an outline it only slipped behind, not a surface
  vec2 edge = smoothstep(vec2(0.0), vec2(0.15), at) * smoothstep(vec2(0.0), vec2(0.15), 1.0 - at);
  // the flatter one looks at a floor, the more it mirrors
  float grazing = 1.0 - abs(dot(look, UP));
  float amount = flat_ * edge.x * edge.y * (1.0 - smoothstep(0.01, 0.04, gap)) * (1.0 - smoothstep(0.15, 0.85, hit / away))
               * (0.75 + 0.25 * grazing) * (1.0 - smoothstep(1500.0, 3000.0, away));
  return vec4(imageSmooth(at) * amount, amount);
}
