#version 330
uniform float reduction;
// LDR：只擷取藍色能量，避免白色卡面文字泛光。四分之一邊長的雙向模糊。
uniform sampler2D texture0;
uniform sampler2D nearGlow;
uniform int mode;
uniform vec2 axis;
in vec2 fragTexCoord;
out vec4 finalColor;
void main(){
    vec2 uv=fragTexCoord;
    vec3 c=texture(texture0,uv).rgb;
    if(mode==0){
        float b=max(c.r,max(c.g,c.b));
        c*=smoothstep(.14,.5,b-min(c.r,min(c.g,c.b)))*smoothstep(.72,1.,b);
    }else if(mode==1){
        vec2 h=1.42*axis/vec2(textureSize(texture0,0));
        c=.4*c+.3*(texture(texture0,uv+h).rgb+texture(texture0,uv-h).rgb);
    }else c+=(.55-reduction)*texture(nearGlow,uv).rgb;
    finalColor=vec4(c,1.);
}
