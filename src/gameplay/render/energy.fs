#version 330
in vec4 fragColor;
in vec2 fragTexCoord;
out vec4 finalColor;
void main(){
    float d=abs(fragTexCoord.y);
    // 亮色校園需要有色邊界；中心保留 HDR 峰值，邊緣柔化。
    float aa=min(.38,fwidth(fragTexCoord.y)*.42);
    float core=1.-smoothstep(.025,.24+aa,d);
    vec3 tint=fragColor.rgb*fragColor.rgb;
    vec3 edge=tint*(1.-.62*smoothstep(.29,.74,d));
    vec3 c=edge+core*(tint*1.65+vec3(.91));
    float alpha=(1.-smoothstep(.32,1.,d))*min(1.,fragColor.a*2.3);
    alpha*=1.-smoothstep(.52,1.,fragTexCoord.x);
    finalColor=vec4(c,alpha);
}
