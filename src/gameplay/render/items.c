#include "internal.h"

static const Color hue[]={{24,138,255,255},{247,28,65,255},{255,85,6,255},
                          {255,189,29,255},{8,255,139,255},{255,149,5,255}};

static void coins(const GPFrame *f)
{
    // 近景保留浮雕。遠景共用旋轉後的八角輪廓，兩色三角扇一次送出。
    Vector3 far[GP_COINS];
    int count=0;
    float limit=gp.quality>=HIGH?-12:-6;
#ifdef GP_TEST
    if(gpReference) limit=-66;
#endif
    for(int j=0;j<f->coinCount && j<GP_COINS;j++){
        Vector3 p=f->coins[j];
        if(p.z>=3 || p.z<=-65) continue;
        if(p.z>limit) GPCoin(p,.29f,f->coinSpin);
        else far[count++]=p;
    }
    if(!count) return;
    Vector3 rim[8];
    float width=.29f*(.35f+.65f*fabsf(cosf(f->coinSpin*DEG2RAD)));
    for(int i=0;i<8;i++) rim[i]=(Vector3){width*cosf(i*PI/4),.29f*sinf(i*PI/4),0};
    rlBegin(RL_TRIANGLES);
    for(int j=0;j<count;j++){
        Vector3 c=far[j];
        for(int i=0;i<8;i++){
            Vector3 a=Vector3Add(c,rim[i]),b=Vector3Add(c,rim[(i+1)%8]);
            rlColor4ub(255,248,130,255);
            rlVertex3f(c.x,c.y,c.z);
            rlColor4ub(255,i<4?185:114,0,255);
            rlVertex3f(a.x,a.y,a.z);
            rlVertex3f(b.x,b.y,b.z);
        }
    }
    rlEnd();
    rlDrawRenderBatchActive();
}

static void decorate(GPItem item,float t)
{
    Vector3 p=item.position;
    int k=item.type;
    Vector3 foot={p.x,.09f,p.z};
    GPGlow(foot,.67f,hue[k],.32f);
    if(k==1){
        Vector3 last={p.x-.47f,p.y+.55f,p.z};
        for(int i=1;i<=8;i++){
            Vector3 next={last.x+.118f,p.y+.55f+.08f*sinf(27*t+3*i),p.z};
            GPStreak(last,next,i<5?RED:BLUE,.022f,.4f);
            last=next;
        }
    }
    if(k==2){
        Vector3 a={p.x+.45f,p.y+.32f,p.z};
        for(int i=0;i<3;i++){
            Vector3 b={a.x+(i==1?-.12f:.14f),a.y-.17f,p.z};
            GPStreak(a,b,GOLD,.032f,.42f);
            a=b;
        }
    }
    if(k==5) GPStreak(foot,(Vector3){p.x,p.y+.8f,p.z-.38f},GOLD,.26f,.08f);
    int n=gp.quality==MEDIUM?2:gp.quality==HIGH?6:10;
    for(int j=0;j<n;j++){
        float a=t+j*2.4f;
        Vector3 point={p.x+.79f*cosf(a),p.y+.61f*sinf(a*3),p.z+.66f*sinf(a)};
        GPSpark(point,hue[k],.095f+.035f*sinf(3*a));
    }
}

void GPDraw(const GPFrame *f,Camera3D camera)
{
    if(!gp.drawing || !f) return;
    if(gp.quality>=HIGH){
        EndShaderMode();
        GPVector(gp.surface,"eye",camera.position);
    }
    Vector3 forward=Vector3Normalize(Vector3Subtract(camera.target,camera.position));
    Vector3 right=Vector3Normalize(Vector3CrossProduct(forward,camera.up));
    Vector3 up=Vector3CrossProduct(right,forward);
    float tangent=tanf(camera.fovy*DEG2RAD*.5f);
    GPItem nearItems[GP_ITEMS];
    int used=0;
    for(int i=0;i<f->count && i<GP_ITEMS;i++){
        GPItem item=f->items[i];
        if((unsigned)item.type>=ITEM_TYPE_COUNT) continue;
        Vector3 d=Vector3Subtract(item.position,camera.position);
        float z=Vector3DotProduct(d,forward),extent=z*tangent;
        if(z<.2f || z>95 || fabsf(Vector3DotProduct(d,right))>extent*gp.width/gp.height+1.5f ||
           fabsf(Vector3DotProduct(d,up))>extent+1.5f) continue;
        bool far=z>18;
        item.position.y+=.1f*sinf(PI*f->time);
        // 跑道上減少側轉，避免薄卡短暫消失。
        GPModel(item,far,24*sinf(PI*f->time/3));
        if(far) continue;
        if(item.type==ITEM_SCHOLARSHIP && gp.quality>=HIGH){
            for(int j=-1;j<=1;j+=2){
                Vector3 coin=Vector3Add(item.position,(Vector3){j*.75f,.3f*sinf(f->time*3+j),0});
                GPCoin(coin,.13f,f->time*125);
            }
        }
        nearItems[used++]=item;
    }
    coins(f);
    if(used && gp.quality!=LOW){
        GPParticlesBegin();
        for(int i=0;i<used;i++) decorate(nearItems[i],f->time);
        GPParticlesEnd();
    }
    GPSkills(f,camera);
    if(gp.quality>=HIGH) BeginShaderMode(gp.linear);
}
