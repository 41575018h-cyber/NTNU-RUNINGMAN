#version 330
in vec3 vertexPosition;
in vec3 vertexNormal;
in vec2 vertexTexCoord;
uniform mat4 mvp;
uniform mat4 matView;
uniform mat4 matModel;
out vec2 uv;
out vec3 normal;
out vec3 eye;

void main() {
    mat4 viewModel = matView * matModel;
    normal = mat3(viewModel) * vertexNormal;
    eye = -(viewModel * vec4(vertexPosition, 1.0)).xyz;
    uv = vertexTexCoord;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
