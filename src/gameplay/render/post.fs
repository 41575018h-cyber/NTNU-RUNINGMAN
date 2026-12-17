#version 330
uniform float reduction;
uniform sampler2D texture0;
uniform sampler2D nearGlow;
uniform sampler2D midGlow;
uniform sampler2D farGlow;
uniform int mode;
uniform int layers;
uniform vec2 axis;
in vec2 fragTexCoord;
out vec4 finalColor;
void main(){
    vec2 uv=fragTexCoord;
    vec3 c=texture(texture0,uv).rgb;
    if(mode==0){
        // 先下採樣再擷取亮部，排除紙白與印刷文字。
        float b=max(c.r,max(c.g,c.b));
        c=min(c,vec3(20.))*smoothstep(1.12,2.1,b);
    }else if(mode==1){
        vec2 h=axis/vec2(textureSize(texture0,0));
        c=c*.227027;
        c+=.316216*(texture(texture0,uv+1.384615*h).rgb+texture(texture0,uv-1.384615*h).rgb);
        c+=.070270*(texture(texture0,uv+3.230769*h).rgb+texture(texture0,uv-3.230769*h).rgb);
    }else{
        vec3 glow=texture(nearGlow,uv).rgb*.28+texture(midGlow,uv).rgb*.29;
        if(layers==3) glow+=texture(farGlow,uv).rgb*.34;
        c+=glow*(1.-reduction);
        // 保留中間調與紙面對比，亮部使用連續指數肩部。
        vec3 over=max(c-.68,vec3(0));
        c=min(c,vec3(.68))+.32*(1.-exp(-over/.32));
        c=pow(max(c,vec3(0)),vec3(1./2.2));
    }
    finalColor=vec4(c,1.);
}
