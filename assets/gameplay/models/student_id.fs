#version 330
in vec2 uv;
in vec3 normal;
in vec3 eye;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
out vec4 finalColor;

void main() {
    vec3 n = normalize(normal);
    vec3 v = normalize(eye);
    vec3 l = normalize(vec3(-0.48, 0.54, 0.84));
    float shine = pow(max(dot(n, normalize(l + v)), 0.0), 64.0);
    float rim = pow(1.0 - clamp(dot(n, v), 0.0, 1.0), 4.0);
    vec3 base = texture(texture0, uv).rgb * colDiffuse.rgb;
    vec3 pvc = base * (0.79 + 0.27 * max(dot(n, l), 0.0));
    finalColor = vec4(pvc + vec3(0.86, 0.94, 1.0) * (0.21 * shine + 0.19 * rim), 1.0);
}
