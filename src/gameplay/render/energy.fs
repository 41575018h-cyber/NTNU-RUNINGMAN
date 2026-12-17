#version 330
in vec4 fragColor;
in vec2 fragTexCoord;
out vec4 finalColor;
void main(){
    float d=abs(fragTexCoord.y);
    float core=exp(-d*d*95.);
    vec3 tint=fragColor.rgb;
    finalColor=vec4(fragColor.a*(tint*exp(-d*d*5.)*1.7+(tint+vec3(.24,.4,.41))*core*3.),1.);
}
