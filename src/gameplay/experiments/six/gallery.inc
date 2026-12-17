// 只有測試場景建立事件；以下繪圖函式僅讀取遊戲狀態。
enum { SINGLE, SIX_ITEMS, TWELVE, FULL, SKILLS, BURST, BREAK, MIXED };
static const char *names[]={"student_id","credit_magnet","energy_drink","perfect_exam",
                            "campus_pass","scholarship","reward_coin"};
static const char *shots[]={"single","six","twelve","twentyfour","skills","burst","break","mixed"};
static const Color hue[]={{24,138,255,255},{247,28,65,255},{255,85,6,255},
                          {255,189,29,255},{8,255,139,255},{255,149,5,255}};
static void (*const original[])(float,float)={DrawStudentId,DrawCreditMagnet,DrawEnergyDrink,
                                              DrawPerfectExam,DrawCampusPass,DrawScholarship};
static Model models[7];
static int focus,viewId,count;
static bool legacy;
static int dots,stars;
static const int limits[]={0,72,192,360};
static const Vector3 finishes[7][6]={
    {{0}},
    {{.23,.13,0},{.23,.82,0},{.24,.18,0},{.27,.68,0},{.38,0,0}},
    {{.28,.23,0},{.25,.81,0},{.4,.27,0},{.28,.14,0}},
    {{.81,0,0},{.81,0,0},{.84,0,0}},
    {{.41,0,0},{.18,0,0},{.21,.12,0},{.7,0,1},{.7,0,0},{.22,.88,0}},
    {{.54,.04,1},{.53,0,0},{.31,.04,1}},
    {{.24,.74,0}}
};

static void unloadPart(Model m)
{
    for(int i=0;i<m.materialCount;i++){
        Texture2D tex=m.materials[i].maps[0].texture;
        if(tex.id && tex.id!=rlGetTextureIdDefault()) UnloadTexture(tex);
    }
    if(m.meshes || m.materials) UnloadModel(m);
}

static void loadGallery(void)
{
    LoadCampusPassTextures();
    models[0]=studentCard;
    const int expected[]={3,5,4,3,6,3,1};
    for(int k=0;k<7;k++){
        const char *path=TextFormat("assets/gameplay/models/%s.glb",names[k]);
        if(k && FileExists(path)) models[k]=LoadModel(path);
        Model m=models[k];
        bool valid=m.meshCount==expected[k] && IsModelValid(m);
        int tris=0;
        for(int j=0;j<m.meshCount;j++){
            Mesh mesh=m.meshes[j];
            tris+=mesh.triangleCount;
            Texture2D *tex=&m.materials[m.meshMaterial[j]].maps[0].texture;
            if(k && tex->width>1){
                GenTextureMipmaps(tex);
                SetTextureFilter(*tex,TEXTURE_FILTER_TRILINEAR);
            }
            if(!mesh.vaoId || !tex->id || (((k==2 && j==3) || (k==3 && j<2) ||
               (k==4 && (j==0 || j==3))) && tex->width<=1)) valid=false;
        }
        if(!valid && k){unloadPart(m);models[k]=(Model){0};}
        printf("%s %s %d triangles\n",names[k],valid?"OK":"fallback",tris);
    }
}

static void freeGallery(void)
{
    for(int k=1;k<7;k++) unloadPart(models[k]);
    UnloadCampusPassTextures();
}

static void prepare(int view,float age)
{
    viewId=view;
    stress=view==MIXED;
    count=(int[]){1,6,12,24,0,0,0,24}[view];
    acquired=view>=SKILLS;
    game.state=GAME_RUNNING;
    game.distance=0;
    ResetGameplay(&game);
    gameplay.nextCoinDistance=gameplay.nextItemDistance=5000;
    impact=pickup=-1;
    timeSec=.26f+age;
    gameplay.itemTime=timeSec;
    camera=(Camera3D){{0,1.64f,3.38f},{0,1,0},{0,1,0},41,CAMERA_PERSPECTIVE};
    if(count>1){
        float z=count==6?6.9f:count==12?9.1f:11.6f;
        camera.position=(Vector3){0,1.7f,z};
        camera.target.y=1.1f;
    }
    if(!acquired) return;
    if(!stress) camera=(Camera3D){{0,1.65f,5.3f},{0,1.13f,0},{0,1,0},42,CAMERA_PERSPECTIVE};
    gameplay.itemTime=0;
    BoundingBox b=PlayerBounds(&game.player);
    GameplayStep step={b,b,0};
    int n=view==BREAK?1:6;
    gameplay.itemCount=n;
    for(int i=0;i<n;i++) gameplay.items[i]=(GameplayItem){i+1u,view==BREAK?ITEM_CAMPUS_PASS:(GameplayItemType)i,1,0};
    GameplayRunResult got=GameplayProcessRun(&game,&step,NULL,0,180);
    check(got.itemsCollected==n,"pickup");
    if(view==BREAK){
        GameplayObstacle obstacle={8,{{-.4f,0,0},{.4f,1,1}}};
        check(GameplayProcessRun(&game,&step,&obstacle,1,180).passConsumed,"pass");
    }
    timeSec=(view==SKILLS?.43f:view==BREAK?.14f:.21f)+age;
    step.dt=fmin(timeSec,1);
    check(GameplayProcessRun(&game,&step,NULL,0,180).processed,"tick");
    if(view==BURST || stress) pickup=timeSec;
    if(view!=BREAK){
        // 固定三條已入帳的飛行軌跡，避免測試因不同亂數改變工作量。
        gameplay.flightCount=3;
        for(int j=0;j<3;j++) gameplay.flights[j]=(CoinFlight){{-2.3f,.5f+j*.58f,0},
                                            fmod(.12+age+.074*j,COIN_FLIGHT_SECONDS)};
    }
}

static void solid(int k,Vector3 p,float size,float angle)
{
    Model m=models[k];
    if(!m.meshCount){
        if(k==6) DrawPrizeCoin(p,size*.15f,angle,0);
        else {rlPushMatrix();rlTranslatef(0,p.y-ITEM_HEIGHT,0);original[k](p.x,p.z);rlPopMatrix();}
        return;
    }
    Matrix transform=MatrixMultiply(MatrixMultiply(MatrixScale(size,size,size),
                        MatrixRotateY(angle*DEG2RAD)),MatrixTranslate(p.x,p.y,p.z));
    for(int j=0;j<m.meshCount;j++){
        // 卡套在最後繪製，避免透明面先寫入深度。
        int i=k==4?(int[]){0,2,3,4,5,1}[j]:j;
        Material mat=m.materials[m.meshMaterial[i]];
        MaterialMap *maps=mat.maps;
        Color saved=maps[0].color;
        if(level>=HIGH){
            mat.shader=pvc;
            vec3(pvc,"finish",finishes[k][i]);
        }else if(k){
            Color c=maps[0].color;
            maps[0].color=(Color){255*powf(c.r/255.f,.455f),255*powf(c.g/255.f,.455f),
                                   255*powf(c.b/255.f,.455f),c.a};
            if(c.a==255 && cardFinish.id) mat.shader=cardFinish;
        }
        DrawMesh(m.meshes[i],mat,transform);
        maps[0].color=saved;
    }
}

typedef struct {Vector3 p;float size,power;Color tint;} Spark;
static Spark pool[360];
static void scatter(int k,Vector3 center,int total,float r)
{
    for(int i=0;i<total && dots<limits[level];i++){
        float a=2.4f*i+timeSec+k,u=fmodf(.58f*timeSec+i*.137f,1);
        float x=cosf(a)*(r+.16f*sinf(7*a));
        Vector3 p=Vector3Add(center,(Vector3){x,1.9f*(u-.5f),r*sinf(a)});
        if(!acquired && p.z>center.z && fabsf(x)<.7f) continue;
        pool[dots++]=(Spark){p,i%5?.023f:.064f,sinf(PI*u)*.76f,i%3?hue[k]:GOLD};
    }
}

static void ringFx(Vector3 c,int k,float r,int segments,float power)
{
    for(int j=0;j<segments;j++){
        float a=j*2*PI/segments,b=(j+1)*2*PI/segments;
        float y=k==3?.22f*sinf(a+timeSec):0;
        float h=k==3?.22f*sinf(b+timeSec):0;
        Vector3 p=Vector3Add(c,(Vector3){r*cosf(a),y,r*sinf(a)});
        Vector3 q=Vector3Add(c,(Vector3){r*cosf(b),h,r*sinf(b)});
        float w=power*(.62f+.36f*cosf(2*a-3*timeSec));
        trail(p,q,(Vector3){0,.041f,0},w,w,k==1 && cosf(a)>0?BLUE:hue[k]);
    }
}

static void bolt(Vector3 p,Vector3 q,Color tint)
{
    Vector3 prev=p;
    for(int i=1;i<=9;i++){
        Vector3 next=Vector3Lerp(p,q,i/9.f);
        if(i!=9) next.y+=.085f*sinf(31*timeSec+2.8f*i);
        trail(prev,next,(Vector3){0,.028f,0},.8f,.8f,tint);
        prev=next;
    }
}

static void extras(int k,Vector3 p,bool far)
{
    int steps=far?16:level==ULTRA?80:40;
    Vector3 foot=Vector3Add(p,(Vector3){0,-.87f,0});
    ringFx(foot,k,.73f,steps,count>6?.38f:.78f);
    if(far) return;
    scatter(k,p,count==1?presets[level].stars:limits[level]/count,.91f);
    if(level>=HIGH){
        foot.y+=.11f;
        ringFx(foot,k,.84f,steps,.42f);
    }
    if(k==1){
        float a=timeSec*PI/3;
        Vector3 axis={.49f*cosf(a),0,-.49f*sinf(a)};
        p.y+=.58f;
        bolt(Vector3Subtract(p,axis),p,RED);
        bolt(p,Vector3Add(p,axis),SKYBLUE);
    }else if(k==2){
        for(int i=-1;i<=1;i+=2){
            bolt(Vector3Add(p,(Vector3){i*.41f,.62f,0}),Vector3Add(p,(Vector3){i*.69f,-.51f,0}),GOLD);
        }
    }else if(k==4){
        for(int j=0;j<6;j++){
            float a=j*PI/3,b=a+PI/3;
            Vector3 u={.9f*cosf(a),.9f*sinf(a),-.18f},v={.9f*cosf(b),.9f*sinf(b),-.18f};
            trail(Vector3Add(p,u),Vector3Add(p,v),Vector3Scale(Vector3Add(u,v),.018f),
                  .32f+.23f*sinf(3*timeSec+a),.34f,hue[k]);
        }
    }else if(k==5){
        trail(Vector3Add(p,(Vector3){0,-.85f,-.4f}),Vector3Add(p,(Vector3){0,1.35f,-.4f}),
              (Vector3){.68f,0,0},.62f,0,GOLD);
    }
}

static void skillTrails(Vector3 c)
{
    if(viewId==BREAK){
        float t=1-(float)gameplay.passFlash;
        for(int i=0;i<24;i++){
            float a=i*2.4f;
            Vector3 d={cosf(a),sinf(a),.6f*sinf(4*a)};
            trail(Vector3Add(c,Vector3Scale(d,.8f+t)),Vector3Add(c,Vector3Scale(d,1+1.5f*t)),
                  (Vector3){-.11f*d.y,.11f*d.x,0},1-t,0,hue[4]);
        }
        return;
    }
    for(int i=0;i<gameplay.flightCount;i++){
        CoinFlight f=gameplay.flights[i];
        float t=f.age/COIN_FLIGHT_SECONDS;
        for(int j=0;j<6;j++) trail(FlightPoint(f.origin,t*j/6),FlightPoint(f.origin,t*(j+1)/6),
                                   (Vector3){0,.038f,0},j*.12f,(j+1)*.12f,GOLD);
    }
    ringFx(c,1,1.22f,48,.45f);
    for(int i=0;i<(level==ULTRA?20:10);i++){
        float x=(i%2?-1:1)*(.45f+.48f*fabsf(sinf(i*13.f)));
        Vector3 p={x,.1f+fmodf(i*.37f+timeSec*3,1.6f),.1f};
        trail(p,Vector3Add(p,(Vector3){x*1.35f,0,1.4f}),(Vector3){0,.047f,0},.39f,0,hue[2]);
    }
    bolt((Vector3){-.73f,.35f,.4f},(Vector3){-1.35f,1.6f,0},GOLD);
    trail((Vector3){0,0,-.5f},(Vector3){0,3.1f,-.5f},(Vector3){.68f,0,0},.58f,0,GOLD);
    for(int k=0;k<6;k++){
        scatter(k,c,limits[level]/8,1.28f);
        if(pickup>=0 && pickup<.9f){
            float t=pickup/.9f;
            ringFx((Vector3){0,.1f+.08f*k,0},k,.7f+3*t,40,.47f*(1-t));
            for(int j=k;j<presets[level].rays;j+=6){
                float a=j*2.4f;
                Vector3 d={cosf(a),sinf(a),.36f*cosf(5*a)};
                trail(Vector3Add(c,Vector3Scale(d,3*t)),Vector3Add(c,Vector3Scale(d,1+3*t)),
                      (Vector3){-.029f*d.y,.029f*d.x,0},0,.58f*(1-t),hue[k]);
            }
        }
    }
}

static void skills(void)
{
    if(legacy){
        stars+=16+22+30;
        DrawGameplay(&game);
        DrawStudentIdShield(&game,PlayerBounds(&game.player),camera.position);
        return;
    }
    Vector3 c=gameplay.effectCenter;
    if(viewId!=BREAK){
        DrawExamEffects();
        stars+=22;
        float t=1-gameplay.scholarshipFx/SCHOLARSHIP_SECONDS;
        if(t<1) DrawPrizeLabel(c,t);
        for(int i=0;i<gameplay.flightCount;i++){
            CoinFlight f=gameplay.flights[i];
            solid(6,FlightPoint(f.origin,f.age/COIN_FLIGHT_SECONDS),.79f,180*timeSec);
        }
        for(int i=0;i<(level==LOW?3:10) && t<1;i++){
            float a=i*PI/5+.21f,u=Clamp((t-.018f*(i%5))/.90f,0,1);
            if(u>0 && u<1) solid(6,Vector3Add(c,PrizeOffset(a,u)),.95f,540*u+37*i);
        }
    }
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);
    if(level>=HIGH && viewId!=BREAK){
        vec3(field,"eye",camera.position);
        number(field,"clockTime",timeSec);
        number(field,"hit",-1);
        for(int j=0;j<2;j++){
            integer(field,"jade",j);
            DrawModel(sphere,c,j?.92f:1.06f,WHITE);
        }
    }else if(level<HIGH){
        if(viewId!=BREAK){
            DrawSphereWires(c,1.04f,6,10,Fade(BLUE,.53f));
            DrawSphereWires(c,.89f,4,6,Fade(GREEN,.52f));
            DrawLine3D((Vector3){-1,0,1},c,ORANGE);
            DrawLine3D((Vector3){1,0,1},c,ORANGE);
        }else DrawSphereWires(c,1.6f-gameplay.passFlash*.6f,4,6,Fade(GREEN,gameplay.passFlash));
    }
    EndBlendMode();
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
}

static void drawItems(void)
{
    dots=stars=cardStars=0;
    if(level>=HIGH){vec3(pvc,"eye",camera.position);vec3(pvc,"finish",Vector3Zero());}
    if(count==1 && focus==0 && !legacy){
        cardAt(0);
        if(level>=HIGH) DrawModelEx(rim,(Vector3){0,.027f,0},(Vector3){1,0,0},90,Vector3One(),WHITE);
    }
    Vector3 spots[24];
    bool visible[24]={0},far[24]={0};
    int cols=count==6?3:count==12?4:6;
    for(int i=0;i<count;i++){
        if(count==1 && !focus && !legacy) break;
        int k=count==1?focus:i%6;
        float x=count==1?0:2.02f*(i%cols-(cols-1)*.5f);
        float y=ITEM_HEIGHT+.1f*sinf(PI*timeSec)+(count==1?0:1.94f*((count/cols-1)*.5f-i/cols));
        Vector3 p=spots[i]=(Vector3){x,y,stress?-2:0};
        Vector3 d=Vector3Subtract(p,camera.position);
        float depth=Vector3DotProduct(d,Vector3Normalize(Vector3Subtract(camera.target,camera.position)));
        float ext=depth*tanf(camera.fovy*DEG2RAD*.5f);
        if(depth< -1.5f || fabsf(x)>ext*W/H+1.5f || fabsf(d.y)>ext+2.4f) continue;
        visible[i]=true;
        far[i]=depth>10 || (level==MEDIUM && depth>7);
        if(legacy){
            stars+=(int[]){0,0,12,12,0,18}[k];
            rlPushMatrix();rlTranslatef(0,y-ITEM_HEIGHT-.1f*sinf(PI*timeSec),0);
            original[k](x,p.z);rlPopMatrix();
        }else{
            if(k==4) p.y-=.19f;
            solid(k,p,k==4?.9f:1,timeSec*60);
            if(k==5 && !far[i]) for(int j=0;j<(level==LOW?2:4);j++){
                float a=j*PI/2+timeSec;
                solid(6,Vector3Add(p,(Vector3){.81f*cosf(a),.38f*sinf(2*a+j),.56f*sinf(a)}),.88f,j*51+timeSec*135);
            }
        }
    }
    if(acquired) skills();
    if(legacy || level==LOW) return;
    rlDrawRenderBatchActive();
    rlDisableDepthMask();rlDisableBackfaceCulling();
    BeginBlendMode(BLEND_ADDITIVE);
    BeginShaderMode(energy);
    rlBegin(RL_QUADS);
    if(count==1 && !focus){ribbons();particles();stars+=cardStars+presets[level].bands;}
    if(acquired) skillTrails(gameplay.effectCenter);
    for(int i=0;i<count;i++) if(visible[i]) extras(count==1?focus:i%6,spots[i],far[i]);
    for(int i=0;i<dots;i++){
        Spark s=pool[i];
        for(int j=0;j<2;j++){
            Vector3 d=j?(Vector3){0,s.size,0}:(Vector3){s.size,0,0};
            Vector3 w={d.y*.2f,d.x*.2f,0};
            trail(Vector3Subtract(s.p,d),s.p,w,0,s.power,s.tint);
            trail(s.p,Vector3Add(s.p,d),w,s.power,0,s.tint);
        }
    }
    rlEnd();EndShaderMode();EndBlendMode();
    rlEnableBackfaceCulling();rlEnableDepthMask();
}
