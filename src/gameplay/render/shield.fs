#version 330
uniform float reduction;
in vec3 pos;
in vec3 norm;
uniform vec3 eye;
uniform float clockTime;
uniform float hit;
uniform int jade;
out vec4 finalColor;
void main(){
    vec3 n=normalize(norm),v=normalize(eye-pos);
    float rim=pow(1.-clamp(dot(n,v),0.,1.),4.1);
    float t=clockTime;
    float flow=sin(n.x*9.+t*2.+sin(n.y*14.-t))+sin(n.z*11.-t*2.3+n.y*6.);
    float bands=pow(.5+.5*cos(21.*n.y+flow*1.3-4.*t),12.);
    float shine=pow(max(dot(n,normalize(vec3(-.45,.71,.52))),0.),75.);
    float filaments=pow(.5+.5*cos(n.x*33.+flow*1.65+6.*n.z+2.*t),24.);
    float pulse=smoothstep(-.25,1.6,flow);
    vec3 c=vec3(.002,.017,.055)+vec3(.035,.55,2.55)*rim*1.55;
    c+=vec3(.025,.38,1.3)*(bands*(.095+rim)+shine+.12*filaments*pulse);
    if(hit>=0. && hit<1.){
        float r=acos(clamp(dot(n,normalize(vec3(.62,.24,.76))),-1.,1.));
        float d=r-hit*2.65;
        float wave=exp(-abs(d)*69.)+.36*exp(-abs(d+.19)*80.);
        c+=vec3(.21,1.6,3.9)*(wave+exp(-5.*r-4.*hit))*(1.-hit);
    }
    if(jade!=0){
        vec2 p=vec2(atan(n.x,n.z)*2.86479,n.y*3.5+t*.38);
        vec2 cell=vec2(1.,1.73205);
        vec2 a=mod(p,cell)-cell*.5,b=mod(p+cell*.5,cell)-cell*.5;
        vec2 g=abs(dot(a,a)<dot(b,b)?a:b);
        float d=max(g.x,dot(g,vec2(.5,.866025)));
        c=vec3(.01,1.,.48)*(.025+rim*1.75+.14*bands+smoothstep(.452,.495,d)*(.36+rim));
    }
    finalColor=vec4(c*(1.-reduction),1.);
}
