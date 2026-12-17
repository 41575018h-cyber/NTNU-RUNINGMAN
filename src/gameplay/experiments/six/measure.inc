static char destination[128];
static int calls,triangles;
#ifdef COUNT_GL
// 靜態 raylib 的 GLAD 入口。保留原始函式，僅記錄實際提交量。
typedef void (__stdcall *Arrays)(unsigned,int,int);
typedef void (__stdcall *Elements)(unsigned,int,unsigned,const void *);
extern Arrays glad_glDrawArrays;
extern Elements glad_glDrawElements;
static Arrays arrays;
static Elements elements;
static void __stdcall countArrays(unsigned mode,int start,int n)
{
    calls++;
    if(mode==4) triangles+=n/3;
    arrays(mode,start,n);
}
static void __stdcall countElements(unsigned mode,int n,unsigned type,const void *ptr)
{
    calls++;
    if(mode==4) triangles+=n/3;
    elements(mode,n,type,ptr);
}
#endif

static void verify(void)
{
    GameplayState snapshot=gameplay;
    Game g=game;
    render();
    rlDrawRenderBatchActive();
    check(!memcmp(&snapshot,&gameplay,sizeof gameplay) && !memcmp(&g,&game,sizeof game),"state or RNG");
    check(!glGetError(),"render");
}

static void savePicture(Image im,const char *path)
{
    // 先完成 PNG 編碼，寫入失敗時列出實際路徑。
    int bytes=0;
    unsigned char *png=ExportImageToMemory(im,".png",&bytes);
    check(png && bytes>0,"encode");
    FILE *f=fopen(path,"wb");
    if(!f){perror(path);exit(1);}
    check(fwrite(png,1,bytes,f)==(size_t)bytes && fclose(f)==0,"png");
    MemFree(png);
}

static void pictures(void)
{
    for(int s=0;s<10;s++){
        focus=s<6?s:0;
        int v=s<6?SINGLE:(int[]){SIX_ITEMS,SKILLS,BURST,BREAK}[s-6];
        const char *name=s<6?names[s]:shots[v];
        Image sheet=GenImageColor(W*2,H*2,BLACK);
        Image pair=GenImageColor(W*2,H,BLACK);
        for(Quality q=LOW;q<=ULTRA;q++){
            check(selectLevel(q),"quality");
            prepare(v,0);
            for(int old=0;old<=(q==ULTRA && s!=9);old++){
                legacy=old;
                verify();
                Image im=LoadImageFromTexture(output.texture);
                check(IsImageValid(im),"pixels");
                ImageFlipVertical(&im);
                if(!old){
                    int x=(q%2)*W,y=(q/2)*H;
                    ImageDrawImage(&sheet,im,x,y,WHITE);
                    ImageDrawText(&sheet,presets[q].name,x+24,y+20,28,SKYBLUE);
                    if(q==ULTRA){
                        savePicture(im,TextFormat("%s/%s.png",destination,name));
                        printf("%s peak %.2f bloom %.2f\n",name,peak(scene),peak(blur[2][1]));
                    }
                }
                if(q==ULTRA){
                    ImageDrawImage(&pair,im,old?0:W,0,WHITE);
                    ImageDrawText(&pair,old?"Before":"After",old?24:W+24,20,28,SKYBLUE);
                }
                UnloadImage(im);
            }
            legacy=false;
        }
        savePicture(sheet,TextFormat("%s/%s_quality.png",destination,name));
        if(s!=9) savePicture(pair,TextFormat("%s/%s_pair.png",destination,name));
        UnloadImage(sheet);UnloadImage(pair);
    }
}

static int ascending(const void *a,const void *b)
{
    double x=*(const double *)a,y=*(const double *)b;
    return (x>y)-(x<y);
}

static void sample(FILE *file,int v,int n,bool cycle)
{
    static double times[60000];
    unsigned query=0;
    if(timers) genQueries(1,&query);
    double cpu=0,gpu=0,total=0,dc=0,tris=0,sparks=0;
    Quality q=level;
    double start=0,ws=0,maxws=0,process=0;
    for(int i=-20;i<n;i++){
        float elapsed=(i+20)%48/100.f;
        prepare(v,elapsed);
        if(!i){ws=maxws=workingMiB();start=GetTime();process=processMs();}
        calls=triangles=0;
        double before=GetTime();
        if(cycle && i>=0) check(selectLevel(i%2?LOW:q),"switch");
        if(query) beginQuery(ELAPSED,query);
        double submit=GetTime();
        render();
        rlDrawRenderBatchActive();
        double cost=GetTime()-submit;
        if(query) endQuery(ELAPSED);
        glFinish();
        double ms=(GetTime()-before)*1000;
        if(i<0) continue;
        if(query){
            unsigned long long ns=0;
            queryResult(query,QUERY_RESULT,&ns);
            gpu+=ns/1e6;
        }
        check(!glGetError(),"GL benchmark");
        total+=times[i]=ms;
        cpu+=cost*1000;
        dc+=calls;tris+=triangles;sparks+=dots+stars;
        if(i%100==0) maxws=fmax(maxws,workingMiB());
        if(i%120==0) PollInputEvents();
    }
    double seconds=GetTime()-start;
    process=processMs()-process;
    if(query) deleteQueries(1,&query);
    qsort(times,n,sizeof(double),ascending);
    int tail=(n+99)/100;
    double low=0;
    for(int i=n-tail;i<n;i++) low+=times[i];
    fprintf(file,"%s,%s,%s,%d,%.2f,%.2f,%.2f,%.4f,%.4f,%.4f,%.4f,",
        presets[q].name,legacy?"before":"after",cycle?"switch":v==MIXED?"soak":v==0?names[focus]:shots[v],
        n,seconds,n*1000/total,tail*1000/low,total/n,times[(95*n+99)/100-1],times[n-tail],cpu/n);
    if(query) fprintf(file,"%.4f,",gpu/n);else fprintf(file,"NA,");
    if(dc) fprintf(file,"%.2f,%.2f,",dc/n,tris/n);else fprintf(file,"NA,NA,");
    fprintf(file,"%.2f,",sparks/n);
    if(process>0) fprintf(file,"%.4f,",process/n);else fprintf(file,"NA,");
    fprintf(file,"%.2f,%.2f,%.2f\n",ws,maxws,workingMiB());
    fflush(file);
    if(cycle) check(!hdrCount && !scene.id,"switch release");
}

static void regression(void)
{
    for(Quality q=MEDIUM;q<=ULTRA;q++){
        for(Fault f=FAIL_SHADER;f<=FAIL_FBO;f++){
            if(q==MEDIUM && f==FAIL_HDR) continue;
            fault=f;
            check(!selectLevel(q) && level==LOW && !scene.id && !bright.id && !hdrCount,"fallback");
            prepare(MIXED,0);
            verify();
        }
    }
    fault=NORMAL;
    puts("PASS all quality fallback paths");
    for(int k=1;k<7;k++){
        Model saved=models[k];
        models[k]=(Model){0};
        focus=k==6?5:k;
        prepare(SINGLE,0);
        verify();
        models[k]=saved;
    }
    focus=0;
    puts("PASS missing models");
    prepare(SKILLS,0);
    GameplayState state=gameplay;
    game.state=GAME_PAUSED;
    BoundingBox b=PlayerBounds(&game.player);
    GameplayStep step={b,b,.5};
    for(int i=0;i<12;i++){
        selectLevel((Quality)(i%4));
        verify();
        check(!GameplayProcessRun(&game,&step,NULL,0,180).processed,"pause");
        check(!memcmp(&state,&gameplay,sizeof state),"pause or switch");
    }
    game.state=GAME_RUNNING;
    ResetGameplay(&game);
    game.distance=0;
    GameplayObstacle obstacle={9,{{-.5f,0,0},{.5f,1,1}}};
    check(GameplayProcessRun(&game,&step,&obstacle,1,180).fatalHit,"death");
    GameplayGameOver(&game);
    check(gameplay.finished,"game over");
    game.state=GAME_RUNNING;
    ResetGameplay(&game);
    check(!gameplay.finished && !gameplay.stats.coins,"restart");
    puts("PASS pause, switch, state, seeds, death, restart");
}

static void report(const char *mode)
{
#ifdef GALLERY_AUDIT
    if(!strcmp(mode,"audit")){
        FILE *out=fopen("build/gallery-resources.csv","w");
        FILE *timing=fopen("build/gallery-timing.csv","w");
        check(out && timing && selectLevel(HIGH),"audit init");
        bool supported=timers;
        for(int run=0;run<3;run++){
            if(run==2) check(selectLevel(ULTRA),"audit Ultra");
            timers=run!=1 && supported;
            double start=GetTime();
            for(int batch=0;batch<10;batch++){
                AuditStartFrame();
                sample(timing,MIXED,20000,false);
                AuditSample(out,run==2?"Ultra":timers?"High":"no-query",(batch+1)*20000,GetTime()-start,0);
            }
        }
        fclose(timing);
        fclose(out);
        return;
    }
#endif
    testGovernor();testFallback();
    if(!strcmp(mode,"pictures")){
        for(int i=1;;i++){
            snprintf(destination,sizeof destination,"build/six-previews-%d",i);
            if(!DirectoryExists(destination)) break;
        }
        printf("%s\n",destination);
        MakeDirectory(destination);pictures();return;
    }
    bool soak=!strcmp(mode,"soak");
    bool endurance=!strcmp(mode,"endurance");
    check(soak || endurance || !strcmp(mode,"bench"),"use live, probe, pictures, bench, soak or endurance");
#ifdef COUNT_GL
    arrays=glad_glDrawArrays;elements=glad_glDrawElements;
    glad_glDrawArrays=countArrays;glad_glDrawElements=countElements;
#endif
    regression();
    for(int i=1;;i++){
        snprintf(destination,sizeof destination,"build/%s-%d.csv",mode,i);
        if(!FileExists(destination)) break;
    }
    printf("%s\n",destination);
    FILE *file=fopen(destination,"w");
    check(file!=NULL,"csv");
    fprintf(file,"quality,version,scene,frames,seconds,fps,low1,ms,p95,p99,submit_ms,gpu_ms,draws,triangles,sparks,process_ms,ws_start,ws_sample_max,ws_end\n");
    for(Quality q=LOW;q<=ULTRA;q++){
        if(!selectLevel(q)) continue;
        memory();
        if(endurance){
            double until=GetTime()+120;
            do sample(file,MIXED,20000,false); while(GetTime()<until);
            continue;
        }
        for(int old=1;old>=0;old--){
            legacy=old;
            if(soak) sample(file,MIXED,12000,false);
            else{
                for(focus=0;focus<6;focus++) sample(file,0,200,false);
                focus=0;
                for(int v=1;v<=BURST;v++) sample(file,v,200,false);
            }
        }
        if(!soak) sample(file,SKILLS,100,true);
    }
    fclose(file);
    autoSelect();
}

static void runLive(int fixed)
{
    int view=SIX_ITEMS;
    bool pause=false,automatic=fixed<0;
    Governor g={.cooldown=1};
    float age=0;
    if(automatic) autoSelect();else selectLevel((Quality)fixed);
    SetTargetFPS(60);
    while(!WindowShouldClose()){
        for(int i=0;i<8;i++) if(IsKeyPressed(KEY_ONE+i)){view=i;age=0;}
        if(IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_LEFT)){
            focus=(focus+(IsKeyPressed(KEY_RIGHT)?1:5))%6;
            view=0;age=0;
        }
        if(IsKeyPressed(KEY_B)) legacy=!legacy;
        if(IsKeyPressed(KEY_SPACE)) pause=!pause;
        if(IsKeyPressed(KEY_A)){automatic=true;autoSelect();g=(Governor){.cooldown=1};}
        for(int i=0;i<4;i++) if(IsKeyPressed(KEY_F1+i)){automatic=false;selectLevel((Quality)i);}
        float dt=GetFrameTime();
        if(!pause && IsWindowFocused()){
            age+=dt;
            if(automatic && level>LOW && overload(&g,dt)) selectLevel((Quality)(level-1));
        }
        prepare(view,fmodf(age,view==BREAK?.55f:view>=SKILLS?.77f:6.f));
        BeginDrawing();render();
        DrawText(TextFormat("%s %s   %s   %s   %d FPS",automatic?"Auto":"Fixed",presets[level].name,
                 view?shots[view]:names[focus],legacy?"Before":"After",GetFPS()),16,14,20,SKYBLUE);
        DrawText("Left / Right: item    1-8: scene    B: compare    F1-F4: quality    A: auto    Space: pause",16,H-30,18,WHITE);
        EndDrawing();
    }
}
