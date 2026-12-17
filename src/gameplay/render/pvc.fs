#version 330
in vec3 pos;
in vec3 norm;
in vec2 uv;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform vec3 eye;
uniform vec3 finish;
out vec4 finalColor;

// GGX 微表面、Schlick Fresnel、Smith 遮蔽；卡片是非金屬，金屬用於展示台。
vec3 fresnel(vec3 f0,float c){return f0+(1.-f0)*pow(clamp(1.-c,0.,1.),5.);}
vec3 light(vec3 n,vec3 v,vec3 l,vec3 radiance,vec3 base,float rough,float metal){
    vec3 h=normalize(v+l);
    float nv=max(.001,dot(n,v)),nl=max(0.,dot(n,l)),nh=max(0.,dot(n,h));
    float a2=rough*rough*rough*rough,k=(rough+1.)*(rough+1.)/8.;
    float d=a2/(3.14159*pow(nh*nh*(a2-1.)+1.,2.));
    vec3 f=fresnel(mix(vec3(.039),base,metal),dot(h,v));
    vec3 spec=d*f/(4.*mix(nv,1.,k)*mix(nl,1.,k));
    return radiance*nl*((1.-f)*(1.-metal)*base/3.14159+spec);
}
vec3 studio(vec3 r){
    vec3 env=mix(vec3(.025,.17,.48),vec3(.49,.69,.92),smoothstep(-.35,.9,r.y));
    env+=vec3(1.4,2.,3.)*exp(-65.*pow(abs(r.x+.69+r.y*.25),2.));
    env+=vec3(.09,1.,3.)*exp(-110.*pow(abs(r.y+.47),2.));
    return env;
}
void main(){
    vec3 n=normalize(norm),v=normalize(eye-pos);
    bool printFace=textureSize(texture0,0).x>1;
    float metal=colDiffuse.r<.4?.88:0.;
    float rough=printFace?.44:(metal>0.?.25:.28);
    if(finish.x>0.){rough=finish.x;metal=finish.y;}
    vec3 base=pow(texture(texture0,uv).rgb,vec3(2.2))*colDiffuse.rgb;
    if(finish.z>0.) base*=.96+.04*sin(uv.x*550.)*sin(uv.y*280.);
    vec3 c=base*.32*(1.-metal);
    c+=light(n,v,normalize(vec3(-.44,.7,1.)),vec3(2.15,2.11,2.06),base,rough,metal);
    c+=light(n,v,normalize(vec3(.88,.14,.67)),vec3(.88,1.03,1.28),base,rough,metal);
    c+=light(n,v,normalize(vec3(.63,.52,-.75)),vec3(.68,2.1,4.4),base,rough,metal);
    c+=studio(reflect(-v,n))*fresnel(mix(vec3(.039),base,metal),dot(n,v));
    if(!printFace && finish.x==0.) c+=vec3(.015,.34,1.15)*max(0.,-n.y);
    // 限制小面積金屬鏡面峰值，避免相機移動時出現閃爍亮點。
    if(metal>0.) c=c/(1.+c/9.);
    finalColor=vec4(c,colDiffuse.a);
}
