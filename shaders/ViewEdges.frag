#version 120

uniform bool show_edges;
uniform bool soft_specular;

varying vec4 color;
varying vec3 eyeNormal;
varying vec3 toEye;
varying vec3 vBC;
varying float shading;

vec3 smoothstep3f(vec3 edge0, vec3 edge1, vec3 x) {
  vec3 t;
  t = clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
  return t * t * (3.0 - 2.0 * t);
}

float edgeFactor() {
  const float th = 1.414; // total thickness of half-edge (per triangle) including fade, (must be >= fade)
  const float fade = 1.414; // thickness of fade (antialiasing) in screen pixels
  vec3 d = fwidth(vBC);
  vec3 a3 = smoothstep((th-fade)*d, th*d, vBC);
  return min(min(a3.x, a3.y), a3.z);
}

float softSpecular() {
  const float strength = 0.18;
  const float shininess = 1.0;

  vec3 V = normalize(toEye);
  vec3 N = normalize(eyeNormal);
  // Keep shading two-sided, including exposed subtraction surfaces.
  if (dot(N, V) < 0.0) N = -N;

  // GLView's lights are opposites. Only the one facing N contributes.
  vec3 L = normalize(gl_LightSource[0].position.xyz);
  float cosine = dot(N, L);
  vec3 sum = V + (cosine < 0.0 ? -L : L);
  if (dot(sum, sum) < 1e-8) return 0.0;
  vec3 H = normalize(sum);
  return strength * abs(cosine) * pow(max(dot(N, H), 0.0), shininess);
}

void main(void) {
  vec4 color_shaded = vec4(color.rgb * shading, color.a);
  if (soft_specular) color_shaded.rgb += vec3(softSpecular());
  if (show_edges) {
    vec4 color_edge = vec4((color.rgb + vec3(1))/2, 1.0);
    gl_FragColor = mix(color_edge, color_shaded, edgeFactor());
  } else {
    gl_FragColor = color_shaded;
  }
}
