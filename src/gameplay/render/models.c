#include "internal.h"
#include "legacy.h"

// 0 是借用的學生證；飲料與獎學金在 Low/Medium 只持有簡化版。
static Model base[7],detail[6];
static bool reduced[6];
static const char *names[]={"student_id","credit_magnet","energy_drink","perfect_exam",
                            "campus_pass","scholarship","reward_coin"};
static const Vector3 finishes[7][6]={
    {{0}},
    {{.23,.13,0},{.23,.82,0},{.24,.18,0},{.27,.68,0},{.38,0,0}},
    {{.28,.23,0},{.25,.81,0},{.4,.27,0},{.28,.14,0}},
    {{.81,0,0},{.81,0,0},{.84,0,0}},
    {{.41,0,0},{.18,0,0},{.21,.12,0},{.7,0,1},{.7,0,0},{.22,.88,0}},
    {{.54,.04,1},{.53,0,0},{.31,.04,1}},
    {{.24,.74,0}}
};

static void drop(Model *m)
{
    for(int i=0;i<m->materialCount;i++){
        MaterialMap *maps=m->materials[i].maps;
        if(!maps) continue;
        Texture2D t=maps[0].texture;
        if(!t.id || t.id==rlGetTextureIdDefault()) continue;
        for(int j=i+1;j<m->materialCount;j++){
            MaterialMap *other=m->materials[j].maps;
            if(other && other[0].texture.id==t.id) other[0].texture.id=0;
        }
        UnloadTexture(t);
    }
    if(m->meshes || m->materials) UnloadModel(*m);
    *m=(Model){0};
}

static bool readModel(Model *m,int k,bool lod)
{
    const int expected[]={3,5,4,3,6,3,1};
    const char *path=TextFormat("assets/gameplay/models/%s%s.glb",names[k],lod?"_lod":"");
    if(!FileExists(path)) return false;
    *m=LoadModel(path);
    bool ok=IsModelValid(*m) && m->meshCount==expected[k];
    int printed=0;
    for(int i=0;ok && i<m->meshCount;i++){
        int idx=m->meshMaterial[i];
        if(idx<0 || idx>=m->materialCount || !m->materials[idx].maps ||
           !m->meshes[i].vaoId || !m->meshes[i].normals){ok=false;break;}
        Texture2D *tex=&m->materials[idx].maps[0].texture;
        if(!tex->id){ok=false;break;}
        if(tex->id!=rlGetTextureIdDefault()){
            printed++;
            GenTextureMipmaps(tex);
            SetTextureFilter(*tex,TEXTURE_FILTER_TRILINEAR);
        }
    }
    if(printed!=(int[]){2,0,1,2,2,0,0}[k]) ok=false;
    if(!ok) drop(m);
    return ok;
}

bool GPModelsInit(void)
{
    if(!LoadStudentIdTextures()) return false;
    base[0]=GameplayCard();
    for(int k=1;k<7;k++){
        bool simplify=k==2 || k==5;
#ifdef GP_TEST
        if(gpReference) simplify=false;
#endif
        if(simplify){
            reduced[k]=readModel(&base[k],k,true);
            if(reduced[k]) continue;
        }
        if(!readModel(&base[k],k,false) && k==4 && !LoadCampusPassTextures()) return false;
    }
    return true;
}

void GPDetail(bool high)
{
    for(int k=2;k<=5;k+=3){
        if(!high) drop(&detail[k]);
        else if(reduced[k] && !detail[k].meshCount) readModel(&detail[k],k,false);
    }
}

void GPModelsFree(void)
{
    GPDetail(false);
    for(int k=1;k<7;k++) drop(&base[k]);
    base[0]=(Model){0};
    UnloadCampusPassTextures();
    UnloadStudentIdTextures();
}

static void draw(int k,Vector3 p,float scale,float angle,bool far)
{
    bool full=k<6 && !far && detail[k].meshCount;
    Model m=full?detail[k]:base[k];
    Matrix transform=MatrixMultiply(MatrixMultiply(MatrixScale(scale,scale,scale),
        MatrixRotateY(angle*DEG2RAD)),MatrixTranslate(p.x,p.y,p.z));
    for(int j=0;j<m.meshCount;j++){
        int i=k==4?(int[]){0,2,3,4,5,1}[j]:j;
        bool skip=k==4 && i==1 && (far || gp.quality==LOW);
#ifdef GP_TEST
        if(gpReference) skip=false;
#endif
        if(skip) continue;
        Material mat=m.materials[m.meshMaterial[i]];
        Color old=mat.maps[0].color;
        if(gp.quality>=HIGH){
            int index=i;
            if(!full && k<6 && reduced[k]) index=k==2?(int[]){3,0,1,2}[i]:(int[]){2,0,1}[i];
            mat.shader=gp.surface;
            GPVector(gp.surface,"finish",finishes[k][index]);
        }else if(k){
            mat.maps[0].color=(Color){255*powf(old.r/255.f,.455f),255*powf(old.g/255.f,.455f),
                                      255*powf(old.b/255.f,.455f),old.a};
            if(old.a==255 && base[0].meshCount) mat.shader=base[0].materials[base[0].meshMaterial[0]].shader;
        }
        DrawMesh(m.meshes[i],mat,transform);
        mat.maps[0].color=old;
    }
}

void GPModel(GPItem item,bool far,float time)
{
    int k=item.type;
    if(!base[k].meshCount){GameplayFallback(item);return;}
    item.position.y+=.1f*sinf(PI*time);
    // 跑道上減少側轉，避免薄卡短暫消失。
    float angle=24*sinf(PI*time/3);
    if(k==4) item.position.y-=.19f;
    draw(k,item.position,k==4?.9f:1,angle,far);
}

void GPCoin(Vector3 p,float r,float angle)
{
    if(base[6].meshCount) draw(6,p,r/.15f,angle,true);
    else DrawCylinderEx(p,Vector3Add(p,(Vector3){0,0,.04f}),r,r,12,GOLD);
}
