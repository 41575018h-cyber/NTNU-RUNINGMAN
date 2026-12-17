#version 330
in vec3 vertexPosition;
in vec3 vertexNormal;
in vec2 vertexTexCoord;
uniform mat4 mvp;
uniform mat4 matModel;
out vec3 pos;
out vec3 norm;
out vec2 uv;
void main(){
    pos=(matModel*vec4(vertexPosition,1.)).xyz;
    norm=mat3(matModel)*vertexNormal;
    uv=vertexTexCoord;
    gl_Position=mvp*vec4(vertexPosition,1.);
}
