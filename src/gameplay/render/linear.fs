#version 330
in vec4 fragColor;
in vec2 fragTexCoord;
uniform sampler2D texture0;
out vec4 finalColor;
void main(){
    vec4 color=fragColor*texture(texture0,fragTexCoord);
    finalColor=vec4(pow(color.rgb, vec3(2.2)),color.a);
}
