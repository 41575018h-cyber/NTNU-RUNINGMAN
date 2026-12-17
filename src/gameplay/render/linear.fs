#version 330
in vec4 fragColor;
out vec4 finalColor;
void main(){
    finalColor=vec4(pow(fragColor.rgb, vec3(2.2)),fragColor.a);
}
