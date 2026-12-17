#version 330
// 兩組共用同一個攝影棚；由相機射線計算地面、接觸陰影與柔焦遠景。
uniform vec3 eye;
uniform vec3 aim;
uniform vec2 resolution;
uniform float fov;
uniform int hdr;
uniform float clockTime;
uniform float elevation;
uniform int player;
out vec4 finalColor;

float hash(vec2 p) { return fract(sin(dot(p,vec2(13.12,77.85)))*42758.54); }
float line(float d, float w) { return 1.-smoothstep(w,w+max(fwidth(d),.0001),abs(d)); }

void main() {
    vec2 st=(2.*gl_FragCoord.xy-resolution)/resolution.y;
    vec3 f=normalize(aim-eye), x=normalize(cross(f,vec3(0,1,0)));
    vec3 ray=normalize(f+tan(radians(fov*.5))*(st.x*x+st.y*cross(x,f)));
    vec3 blue=vec3(.06,.42,1.);
    vec3 bg=vec3(.026,.047,.121)+vec3(.03,.15,.31)*exp(-2.*length(st-vec2(.15,-.32)));
    bg+=vec3(.09,.065,.19)*exp(-3.*length(st-vec2(-1.12,.25)));
    for(int i=0;i<3;i++){
        vec2 p=st*vec2(11,7)+float(i)*.58;
        float h=hash(floor(p)),d=length(fract(p)-.5);
        bg+=mix(blue,vec3(.9,.66,.4),step(.85,h))*smoothstep(.75,1.,h)
            *(.075/(1.+30.*d*d)+.10*(1.-smoothstep(.03,.16,d)));
    }
    if(ray.y<-.001){
        vec2 q=eye.xz-eye.y*ray.xz/ray.y;
        float r=length(q), a=atan(q.y,q.x);
        vec3 floorColor=vec3(.048,.089,.164)+.04*blue*exp(-r);
        floorColor+=blue*(.043*line(r-1.42,.004)+.08*line(r-1.45,.002)
                      +.068*line(r-1.76,.003)+.2*line(r-1.6,.02)*step(.97,cos(48.*a)));
        floorColor+=.045*blue*exp(-4.*abs(r-1.43));
        vec2 shadow=(q-vec2(.15,-.13)*elevation)/vec2(.78,.29+.24*elevation);
        if(player!=0) shadow=q/vec2(.56,.45);
        floorColor*=1.-.85*exp(-dot(shadow,shadow)*1.4);
        bg=mix(bg,floorColor,exp(-.018*r*r));
    }
    bg*=1.-.18*dot(st,st);
    vec3 color=pow(max(bg,vec3(0)),vec3(2.2));
    if(hdr!=0 && ray.y<-.001){
        vec2 q=eye.xz-eye.y*ray.xz/ray.y;
        float r=length(q),a=atan(q.y,q.x);
        float s=player==0?1.:1.26;
        float d=r/s-.684-.016*sin(3.14159*clockTime);
        float glow=exp(-9.*abs(d));
        color+=vec3(.006,.12,.6)*glow;
        color+=vec3(.12,1.5,5.)*(line(d,.005)+.52*line(d+.057,.002));
        color+=vec3(.05,.73,4.)*line(d-.119,.009)*smoothstep(-.3,.45,cos(4.*a+clockTime*2.));
        color+=vec3(.27,1.8,4.)*line(d-.163,.021)*smoothstep(.95,.99,cos(64.*a));
    }
    finalColor=vec4(hdr!=0?color:bg,1.);
}
