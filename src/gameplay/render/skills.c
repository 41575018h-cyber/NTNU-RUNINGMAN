#include "internal.h"
#include "legacy.h"

static const Color ice={19,123,255,255}, jade={0,187,109,255};
static const Color hot={255,67,5,255}, sun={255,160,0,255};
static const Color north={255,19,55,255}, south={36,86,255,255};

static Vector3 offset(Vector3 c,float x,float y,float z)
{
    return (Vector3){c.x+x,c.y+y,c.z+z};
}

// 同一條曲線用於腳底、側弧和護盾。軸向量決定傾角與橢圓比例。
static void arc(Vector3 c,Vector3 x,Vector3 y,float angle,float span,Color color,float w,float alpha)
{
    int steps=(int)((float[]){16,24,36,48}[gp.quality]*fabsf(span)/(2*PI))+2;
    Vector3 last=c;
    for(int i=0;i<=steps;i++){
        float u=(float)i/steps, a=angle+span*u;
        Vector3 p=Vector3Add(c,Vector3Add(Vector3Scale(x,cosf(a)),Vector3Scale(y,sinf(a))));
        if(i) GPRibbon(last,p,color,w*(1-.88f*(i-1)/steps),w*(1-.88f*u),alpha);
        last=p;
    }
}

static void orbit(Vector3 c,float r,float tilt,float phase,Color color,float w,float alpha)
{
    for(int j=0;j<2;j++)
        arc(c,(Vector3){r,tilt,0},(Vector3){0,.12f,r},phase+j*PI,2.91f,color,w,alpha);
}

static void shield(const GPFrame *f,Camera3D camera)
{
    bool blue=f->active[ITEM_STUDENT_ID],green=f->active[ITEM_CAMPUS_PASS];
    if(gp.quality<HIGH || (!blue && !green)) return;
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    GPVector(gp.field,"eye",camera.position);
    GPFloat(gp.field,"clockTime",f->time);
    GPFloat(gp.field,"hit",f->hitAge);
    GPFloat(gp.field,"reduction",blue && green?.41f:.08f);
    for(int j=0;j<2;j++){
        if(j?!green:!blue) continue;
        GPInt(gp.field,"jade",j);
        DrawModel(gp.sphere,f->center,j?.94f:1.06f,WHITE);
    }
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
}

static void field(const GPFrame *f,float t,bool green)
{
    Vector3 c=f->center;
    Color color=green?jade:ice;
    float r=green?.97f:1.07f;
    for(int j=0;j<2;j++){
        float a=j*PI+t*(green?2:-2);
        arc(c,(Vector3){r,0,0},(Vector3){0,r,-.24f},a,3.14f,color,.058f,.45f);
        if(green) continue;
        // 電弧沿盾面兩側移動，保留正中央的角色輪廓。
        Vector3 last=c;
        int n=gp.quality==LOW?5:12;
        for(int i=0;i<=n;i++){
            float u=(float)i/n, b=j*PI-.68f+1.24f*u+.26f*sinf(t*3);
            float radius=r+.055f+.066f*sinf(u*33+t*9)+.025f*sinf(u*11-t*4);
            Vector3 p=offset(c,radius*cosf(b),radius*sinf(b),.2f);
            if(i) GPStreak(last,p,ice,.026f,.46f);
            last=p;
        }
        GPSpark(last,SKYBLUE,.11f);
    }
    if(green){
        orbit(c,1.1f,.42f*sinf(t*2),t*3,jade,.072f,.46f);
        if(gp.quality>=HIGH) orbit(c,1.04f,-.35f,-t*2,jade,.031f,.31f);
    }else if(f->hitAge>=0 && f->hitAge<.65f){
        float u=f->hitAge/.65f;
        orbit(c,1.03f+.66f*u,.3f,t*3,ice,.13f*(1-u),.5f*(1-u));
        for(int i=0;i<8;i++){
            float a=i*PI/4;
            GPSpark(offset(c,1.25f*cosf(a),sinf(a),.45f),SKYBLUE,.17f*(1-u));
        }
    }
}

static void magnet(const GPFrame *f,Vector3 foot,float t)
{
    int layers=gp.quality==LOW?1:gp.quality==ULTRA?3:2;
    for(int side=-1;side<=1;side+=2){
        Color color=side<0?north:south;
        for(int j=0;j<layers;j++){
            float u=.5f+.5f*sinf(t*3+2*j),r=.73f+u*.31f+j*.11f;
            arc(offset(foot,0,.14f+j*.12f,0),(Vector3){side*r,.12f,0},
                (Vector3){0,.17f,r},-1.46f,2.95f,color,.09f-j*.019f,.46f-j*.06f);
        }
        arc(f->center,(Vector3){side*.94f,0,0},(Vector3){0,.79f,-.38f},
            -1.32f,2.52f,color,.065f,.42f);
        float a=1.3f*sinf(t*2);
        GPSpark(offset(f->center,side*.95f*cosf(a),.8f*sinf(a),0),color,.14f);
    }
    for(int j=0;j<f->flightCount && j<(gp.quality==LOW?2:6);j++){
        Vector3 p=f->flights[j],tail=f->trail[j];
        if(Vector3DistanceSqr(p,tail)<.001f) continue;
        GPRibbon(p,tail,p.x<foot.x?north:south,.084f,.009f,.46f);
        GPSpark(p,sun,.14f);
    }
}

static void boost(Vector3 foot,float t)
{
    orbit(foot,.59f,0,t*4,hot,.085f,.48f);
    int layers=(int[]){1,2,3,4}[gp.quality];
    for(int side=-1;side<=1;side+=2){
        for(int j=0;j<layers;j++){
            float wave=sinf(3*t+j*2+side),x=side*(.28f+.136f*j);
            Vector3 a=offset(foot,x,.09f+j*.065f,0);
            Vector3 b=offset(foot,1.52f*x,.04f+j*.06f,2.02f-j*.24f+.19f*wave);
            if(gp.quality>LOW)
                GPRibbon(a,offset(a,-side*.13f,.04f,-.21f),hot,j==0?.147f:.077f,0,.42f);
            GPRibbon(a,b,j==1?sun:hot,j==0?.147f:.077f,0,.48f);
            if(!j) GPRibbon(a,b,sun,.064f,0,.47f);
        }
        if(gp.quality!=LOW) for(int i=0;i<layers+2;i++){
            float u=fmodf(t*8/(2*PI)+i*.381f,1);
            Vector3 p=offset(foot,side*(.4f+u*.64f+.1f*sinf(i*4)),.25f+.22f*sinf(i)*u,1.77f*u);
            GPRibbon(p,offset(p,side*.09f,0,.26f),hot,.045f,0,.43f*(1-u));
            GPSpark(p,sun,.12f*sinf(PI*u));
        }
    }
}

static void reward(const GPFrame *f,float t)
{
    float u=1-f->prize;
    int count=(int[]){3,5,8,12}[gp.quality];
    float size=.16f*Clamp((1-u)*5,0,1);
    for(int j=0;j<count;j++){
        float side=j%2?1:-1, a=j*2.4f;
        float x=side*(.56f+.72f*fabsf(sinf(a)))*fminf(1,.35f+4*u);
        float y=4*u*(1-u)*(1.05f+.56f*cosf(a))-1.48f*u;
        Vector3 p=offset(f->center,x,y,.36f+.48f*sinf(t+a));
        if(p.y>f->groundY+.06f) GPCoin(p,size,720*u+35*j);
    }
}

static void stars(Vector3 c,float t,float intensity,bool prize)
{
    int count=(int[]){4,7,11,16}[gp.quality];
    for(int i=0;i<count;i++){
        float a=i*2.4f+t,u=.5f+.5f*sinf(t*3+i*1.61f);
        Vector3 p=offset(c,(i%2?1:-1)*(.57f+.61f*u),.72f*sinf(a),.47f*cosf(a));
        float r=(.077f+.091f*u)*intensity;
        if(gp.quality==LOW){
            GPStreak(offset(p,0,-r,0),offset(p,0,r,0),sun,.034f,.45f);
            GPStreak(offset(p,-r,0,0),offset(p,r,0,0),sun,.034f,.45f);
        }else GPSpark(p,i%3 || prize?sun:GOLD,r);
    }
    if(!prize) orbit(offset(c,0,-.58f,0),.82f,.17f,t*2,sun,.053f,.39f);
}

static void burst(Vector3 c,int k,float u,bool ending)
{
    const Color colors[]={ice,north,hot,sun,jade,sun};
    int n=(int[]){6,10,14,20}[gp.quality];
    float fade=1-u;
    for(int i=0;i<n;i++){
        float a=2*PI*i/n+.36f*u;
        Color color=k==1 && i%2?south:colors[k];
        float r=ending?1.13f-.69f*u:.56f+.91f*(1-fade*fade);
        Vector3 p=offset(c,r*cosf(a),r*.68f*sinf(a),.53f);
        float len=(ending?-.22f:.34f)*fade;
        GPRibbon(p,offset(p,len*cosf(a),len*sinf(a),0),color,.085f*fade,0,.52f*fade);
        if(i%2==0) GPSpark(p,color,.15f*fade);
    }
}

static void shatter(Vector3 c,float u)
{
    int n=(int[]){8,12,16,24}[gp.quality];
    for(int i=0;i<n;i++){
        float a=i*2*PI/n,r=.91f+.72f*u+.13f*sinf(4*i);
        Vector3 p=offset(c,r*cosf(a),r*.71f*sinf(a)+.36f*u-.75f*u*u,.64f+.32f*cosf(i));
        Vector3 tip=offset(p,.33f*cosf(a+u),.37f*sinf(a+u),.12f);
        GPRibbon(p,tip,jade,.13f*(1-u),.013f,.53f*(1-u));
        GPSpark(tip,jade,.1f*(1-u));
    }
}

void GPSkills(const GPFrame *f,Camera3D camera)
{
    bool visible=f->flash>0 || f->prize>0 || f->flightCount>0;
    for(int i=0;i<ITEM_TYPE_COUNT;i++) visible |= f->active[i] || f->release[i]>0;
    if(!visible) return;
    Vector3 c=f->center,foot={c.x,f->groundY+.13f,c.z};
    float t=f->time*PI/3;
    GameplayLabels(offset(c,0,-.45f+.11f*sinf(3*t),0),f->active[ITEM_PERFECT_EXAM],f->prize);
    for(int i=0;i<f->flightCount && i<GP_COINS;i++) GPCoin(f->flights[i],.135f,f->time*170);
    if(f->prize>0) reward(f,t);
    shield(f,camera);
    GPParticlesBegin();
    if(f->active[ITEM_STUDENT_ID]) field(f,t,false);
    if(f->active[ITEM_CAMPUS_PASS]) field(f,t,true);
    if(f->active[ITEM_CREDIT_MAGNET]) magnet(f,foot,t);
    if(f->active[ITEM_ENERGY_DRINK]) boost(foot,t);
    if(f->active[ITEM_PERFECT_EXAM]) stars(c,t,1,false);
    if(f->prize>0) stars(c,t*2,fminf(1,5*f->prize),true);
    if(f->flash>0) shatter(c,1-f->flash);
    for(int k=0;k<ITEM_TYPE_COUNT;k++){
        if((f->pickupMask&(1u<<k)) && f->pickupAge>=0 && f->pickupAge<.48f)
            burst(c,k,f->pickupAge/.48f,false);
        if(f->release[k]>0 && !(k==ITEM_CAMPUS_PASS && f->flash>0))
            burst(c,k,1-f->release[k],true);
    }
    GPParticlesEnd();
}
