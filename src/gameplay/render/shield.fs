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
    float rim=pow(1.-clamp(dot(n,v),0.,1.),2.1);
    float t=clockTime;
    float flow=sin(n.x*9.+t*2.+sin(n.y*14.-t))+sin(n.z*11.-t*2.3+n.y*6.);
    float bands=pow(.5+.5*cos(21.*n.y+flow*1.3-4.*t),12.);
    float shine=pow(max(dot(n,normalize(vec3(-.45,.71,.52))),0.),75.);
    float filaments=pow(.5+.5*cos(n.x*33.+flow*1.65+6.*n.z+2.*t),24.);
    float pulse=smoothstep(-.25,1.6,flow);
    vec2 p=vec2(atan(n.x,n.z)*2.86479,n.y*3.5);
    vec2 cell=vec2(1.,1.73205);
    vec2 a=mod(p,cell)-cell*.5,b=mod(p+cell*.5,cell)-cell*.5;
    vec2 g=abs(dot(a,a)<dot(b,b)?a:b);
    float d=max(g.x,dot(g,vec2(.5,.866025)));
    float hex=smoothstep(.44,.49,d);
    float stream=pow(.5+.5*cos(8.*n.y+flow-6.283185*t),5.);
    vec3 tint=jade!=0?vec3(.002,.71,.26):vec3(.004,.21,1.);
    float lines=jade!=0 ? bands*.42+.12*hex : hex*(.26+.38*stream)+filaments*pulse*.32;
    vec3 c=tint*(.75+1.9*rim+stream*.5)+vec3(.1,.56,.66)*(rim+shine+lines);
    float opacity=.033+.94*rim+lines+.4*shine;
    if(jade==0 && hit>=0. && hit<1.){
        float r=acos(clamp(dot(n,normalize(vec3(.62,.24,.76))),-1.,1.));
        float d=r-hit*2.65;
        float wave=(exp(-abs(d)*22.)+.55*exp(-abs(d+.19)*32.))*(1.-hit);
        c+=vec3(.73,1.6,3.9)*wave;
        opacity+=2.*wave;
    }
    finalColor=vec4(c,min(.95,opacity)*(1.-reduction));
}
