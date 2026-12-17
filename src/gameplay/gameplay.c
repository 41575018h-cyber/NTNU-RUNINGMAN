#include "gameplay.h"
#include "player/player.h" // 碰撞分類與危機/保護查詢（輕擦不直接判死）
#include "render/legacy.h"
#include "rlgl.h"
#include "raymath.h"
#include <limits.h>
#include <math.h>
#include <stddef.h>

#define POINTS_PER_METER 10
#define POINTS_PER_COIN 50
#define LEVEL_DISTANCE 100.0f
#define SPEED_STEP 1.0f
#define MAX_SPEED 16.0f

#define MAX_COINS GP_COINS
#define COIN_START 12.0f
#define COIN_SPACING 3.0f
#define COIN_LOOKAHEAD 120.0f
#define COIN_RECYCLE 6.0f
#define COIN_HEIGHT 1.0f
#define COIN_HALF_SIZE 0.35f
#define COIN_RADIUS 0.30f
#define COIN_THICKNESS 0.08f
#define COIN_SPIN_PERIOD 2.0f
#define COIN_MARGIN 0.5f
#define COIN_MAX_SWEEP_DISTANCE 12.0f
#define ITEM_START 45.0f
#define ITEM_LOOKAHEAD 120.0f
#define ITEM_RECYCLE 6.0f
#define MAGNET_RADIUS 7.0
#define COIN_FLIGHT_SECONDS 0.38
#define SCHOLARSHIP_SECONDS 1.15
#define DRINK_FACTOR 1.3
#define RUN_MAX_SPEED (MAX_SPEED * DRINK_FACTOR)
// 僅消除逐幀倒數的累積尾差，不用於兩次碰撞的先後比較。
#define TIMER_RESIDUE 1e-12

static const double itemDuration[ITEM_TYPE_COUNT] = {
    [ITEM_STUDENT_ID] = 5, [ITEM_CREDIT_MAGNET] = 8, [ITEM_ENERGY_DRINK] = 5,
    [ITEM_PERFECT_EXAM] = 10, [ITEM_CAMPUS_PASS] = 10, [ITEM_SCHOLARSHIP] = 0
};

typedef struct {
    bool active;
    int lane;
    float distance;  // 固定里程，不隨每幀移動
} Coin;

// 已入帳金幣的視覺副本，不佔用場上金幣槽位。
typedef struct {
    Vector3 origin;
    double age;
} CoinFlight;

typedef struct {
    bool valid;
    float distance;
    BoundingBox playerBox;
} CoinMotion;

typedef struct {
    GameplayStats stats;
    int difficulty;
    bool initialized;
    bool finished;
    Coin coins[MAX_COINS];
    float nextCoinDistance;
    int lastCoinLane;
    unsigned int coinSeed;
    double coinSpinTime;  // 本圈已經過的秒數，重開時隨 GameplayState 歸零
    double itemTime;      // 場上道具共用的六秒動畫週期
    CoinFlight flights[MAX_COINS];
    int flightCount;
    Vector3 effectCenter;  // 最後提交的玩家盒中心，供磁力與加速特效共用
    double passFlash;      // 抵擋後的碎光強度，僅供繪製，不代表可抵擋次數
    double scholarshipFx;  // 已入帳獎學金的演出剩餘秒數，不參與拾取或計分
    CoinMotion previousCoinMotion;
    GameplayItem items[GAMEPLAY_MAX_ITEMS];
    int itemCount;
    unsigned int itemSeed;
    unsigned int nextItemId;
    float nextItemDistance;
    GameplayItemType bag[ITEM_TYPE_COUNT];
    int bagLeft;
    double remaining[ITEM_TYPE_COUNT];
    int bonusScore;
    int contacts[GAMEPLAY_MAX_OBSTACLES];  // 已免除且尚未分離的障礙物 ID
    int contactCount;
    double runDistance;  // 保留分段推進後的精度，避免小數公尺反覆捨入
} GameplayState;

static GameplayState gameplay;

static bool ValidDistance(float distance)
{
    return isfinite(distance) && distance >= 0.0f;
}

static int CalculateScore(double distance, int coins)
{
    // 先以 double 計算完整公尺及金幣分數，限制範圍後才轉整數。
    double score = floor(distance) * POINTS_PER_METER + (double)coins * POINTS_PER_COIN
                   + gameplay.bonusScore;
    return score >= INT_MAX ? INT_MAX : (int)score;
}

static int DifficultyAt(double distance)
{
    int maxLevel = 1 + (int)((MAX_SPEED - RUN_SPEED) / SPEED_STEP);
    return 1 + (int)fmin(distance / LEVEL_DISTANCE, maxLevel - 1);
}

static double RunSpeed(int difficulty)
{
    double base = RUN_SPEED + (difficulty - 1) * (double)SPEED_STEP;
    return gameplay.remaining[ITEM_ENERGY_DRINK] > 0 ? base * DRINK_FACTOR : base;
}

static void UpdateDifficulty(Game *game)
{
    gameplay.difficulty = DifficultyAt(game->distance);
    game->speed = (float)RunSpeed(gameplay.difficulty);
}

void InitGameplay(void)
{
    if (gameplay.initialized) return;

    gameplay.difficulty = 1;
    gameplay.nextCoinDistance = COIN_START;
    gameplay.lastCoinLane = 1;
    gameplay.coinSeed = 20261213u;
    gameplay.itemSeed = 20261216u;
    gameplay.nextItemDistance = ITEM_START;
    gameplay.nextItemId = 1;
    gameplay.initialized = true;
}

void ResetGameplay(Game *game)
{
    if (!game) return;
    int best = gameplay.stats.best;
    gameplay = (GameplayState){0};
    InitGameplay();
    gameplay.stats.best = best;
    game->speed = RUN_SPEED;
}

void UpdateGameplay(Game *game, float dt)
{
    if (!game || game->state != GAME_RUNNING || gameplay.finished ||
        !ValidDistance(game->distance) || !isfinite(dt) || dt < 0.0f) {
        gameplay.previousCoinMotion.valid = false;
        return;
    }

    InitGameplay();
    // 距離由 main 更新；動畫只在遊戲進行時推進，每兩秒轉一圈。
    if (dt > 0.0f) {
        gameplay.coinSpinTime = fmod(gameplay.coinSpinTime + dt, COIN_SPIN_PERIOD);
    }
    gameplay.stats.score = CalculateScore(game->distance, gameplay.stats.coins);
    UpdateDifficulty(game);
}

// 道具版保留精確里程；主程式另給里程時則沿用舊入口的值。
static double CurrentDistance(const Game *game)
{
    return game->distance == (float)gameplay.runDistance ? gameplay.runDistance : game->distance;
}

static void FinishRun(Game *game, double distance)
{
    gameplay.stats.score = CalculateScore(distance, gameplay.stats.coins);
    gameplay.stats.newRecord = gameplay.stats.score > gameplay.stats.best;
    if (gameplay.stats.newRecord) {
        gameplay.stats.best = gameplay.stats.score;
    }
    gameplay.finished = true;
    gameplay.passFlash = 0;
    gameplay.scholarshipFx = 0;
    gameplay.flightCount = 0;
    gameplay.contactCount = 0;
    for (int i = 0; i < ITEM_TYPE_COUNT; i++) gameplay.remaining[i] = 0;
    gameplay.difficulty = DifficultyAt(distance);
    game->speed = (float)RunSpeed(gameplay.difficulty);
    gameplay.previousCoinMotion.valid = false;
    game->state = GAME_OVER;
}

void GameplayGameOver(Game *game)
{
    if (!game || game->state != GAME_RUNNING || gameplay.finished || !ValidDistance(game->distance)) return;
    InitGameplay();
    FinishRun(game, CurrentDistance(game));
}

GameplayStats GetGameplayStats(void)
{
    return gameplay.stats;
}

GameplayItemStats GetGameplayItemStats(void)
{
    GameplayItemStats stats = {0};
    for (int i = 0; i < ITEM_TYPE_COUNT; i++) {
        stats.duration[i] = itemDuration[i];
        stats.remaining[i] = gameplay.remaining[i];
    }
    stats.bonusScore = gameplay.bonusScore;
    stats.passAvailable = gameplay.remaining[ITEM_CAMPUS_PASS] > 0;
    stats.speedMultiplier = gameplay.remaining[ITEM_ENERGY_DRINK] > 0 ? (float)DRINK_FACTOR : 1.0f;
    return stats;
}

int GetGameplayItems(GameplayItem items[GAMEPLAY_MAX_ITEMS])
{
    if (!items) return 0;
    for (int i = 0; i < gameplay.itemCount; i++) items[i] = gameplay.items[i];
    return gameplay.itemCount;
}

static bool ValidBox(BoundingBox box)
{
    return isfinite(box.min.x) && isfinite(box.max.x) && box.min.x <= box.max.x &&
           isfinite(box.min.y) && isfinite(box.max.y) && box.min.y <= box.max.y &&
           isfinite(box.min.z) && isfinite(box.max.z) && box.min.z <= box.max.z;
}

static bool ValidObstacles(const BoundingBox *obstacles, int count)
{
    if (count < 0 || (count > 0 && !obstacles)) return false;
    for (int i = 0; i < count; i++) {
        if (!ValidBox(obstacles[i])) return false;
    }
    return true;
}

bool GameplayOverlaps(BoundingBox playerBox, BoundingBox objectBox)
{
    return ValidBox(playerBox) && ValidBox(objectBox) && CheckCollisionBoxes(playerBox, objectBox);
}

static BoundingBox GameplayToWorldBounds(BoundingBox obstacleBox, float distance)
{
    // 世界 Z = 跑步距離 - 障礙物里程，方向反轉後要交換上下界。
    BoundingBox worldBox = obstacleBox;
    worldBox.min.z = distance - obstacleBox.max.z;
    worldBox.max.z = distance - obstacleBox.min.z;
    return worldBox;
}

bool GameplayHitsObstacle(BoundingBox playerBox, BoundingBox obstacleBox, float distance)
{
    if (!isfinite(distance) || !ValidBox(obstacleBox)) return false;
    BoundingBox worldBox = GameplayToWorldBounds(obstacleBox, distance);
    return GameplayOverlaps(playerBox, worldBox);
}

// gap >= 0 表示符合一個重疊條件。只有跨越邊界時才需計算交點。
static bool ClipOverlapInterval(double startGap, double endGap, double *enter, double *exit)
{
    if (startGap < 0 && endGap < 0) return false;
    if (startGap >= 0 && endGap >= 0) return true;

    double t = startGap / (startGap - endGap);
    if (startGap < 0) {
        if (t > *enter) *enter = t;
    } else {
        if (t < *exit) *exit = t;
    }
    return *enter <= *exit;
}

// 先將角色轉成里程盒，再對每個等速區段求首次接觸。分段點不捨入成 float。
typedef struct {
    double min[3], max[3];
} MileageBox;

static MileageBox AtDistance(BoundingBox box, double distance)
{
    return (MileageBox){{box.min.x, box.min.y, distance - box.max.z},
                        {box.max.x, box.max.y, distance - box.min.z}};
}

static bool BoxContact(MileageBox a, MileageBox b, BoundingBox objectBox, double *hitTime)
{
    const double low[] = {objectBox.min.x, objectBox.min.y, objectBox.min.z};
    const double high[] = {objectBox.max.x, objectBox.max.y, objectBox.max.z};
    double enter = 0.0, exit = 1.0;
    for (int i = 0; i < 3; i++) {
        if (!ClipOverlapInterval(a.max[i] - low[i], b.max[i] - low[i], &enter, &exit) ||
            !ClipOverlapInterval(high[i] - a.min[i], high[i] - b.min[i], &enter, &exit)) return false;
    }
    *hitTime = enter;
    return true;
}

static bool SweepContact(BoundingBox previousPlayerBox, float previousDistance,
                         BoundingBox currentPlayerBox, float currentDistance,
                         BoundingBox objectBox, double *hitTime)
{
    if (!isfinite(previousDistance) || !isfinite(currentDistance) ||
        !ValidBox(previousPlayerBox) || !ValidBox(currentPlayerBox) || !ValidBox(objectBox)) return false;
    return BoxContact(AtDistance(previousPlayerBox, previousDistance),
                      AtDistance(currentPlayerBox, currentDistance), objectBox, hitTime);
}

bool GameplaySweepHit(BoundingBox previousPlayerBox, float previousDistance,
                      BoundingBox currentPlayerBox, float currentDistance,
                      BoundingBox objectBox, float *hitTime)
{
    double time;
    if (!SweepContact(previousPlayerBox, previousDistance, currentPlayerBox, currentDistance,
                      objectBox, &time)) return false;
    if (hitTime) *hitTime = (float)time;
    return true;
}

static bool ContinuousMotion(const GameplayMotion *motion)
{
    return motion->hasPrevious && motion->previousDistance <= motion->currentDistance;
}

// 金幣和障礙物共用時間基準。非連續移動只能確認終點是否重疊。
static bool MotionHit(const GameplayMotion *motion, BoundingBox box, double *time)
{
    if (ContinuousMotion(motion)) {
        return SweepContact(motion->previousPlayerBox, motion->previousDistance,
                            motion->currentPlayerBox, motion->currentDistance, box, time);
    }
    *time = 1.0f;
    return GameplayHitsObstacle(motion->currentPlayerBox, box, motion->currentDistance);
}

// 公開結果的 float 時間僅供回報，金幣截止時間仍使用原始 double。
static GameplayObstacleHit FindFirstObstacleHit(const GameplayMotion *motion,
                                              const BoundingBox *obstacles, int obstacleCount,
                                              double *exactTime)
{
    GameplayObstacleHit first = {.obstacleIndex = -1};
    if (!motion || !ValidDistance(motion->currentDistance) || !ValidBox(motion->currentPlayerBox) ||
        (motion->hasPrevious && (!ValidDistance(motion->previousDistance) ||
                                 !ValidBox(motion->previousPlayerBox))) ||
        !ValidObstacles(obstacles, obstacleCount)) return first;

    first.valid = true;
    double firstTime = 0.0;
    for (int i = 0; i < obstacleCount; i++) {
        double time;
        if (!MotionHit(motion, obstacles[i], &time)) continue;
        if (first.hit && time >= firstTime) continue;
        first.hit = true;
        first.obstacleIndex = i;
        firstTime = time;
    }
    if (first.hit) {
        double end = motion->currentDistance;
        double start = ContinuousMotion(motion) ? motion->previousDistance : end;
        if (exactTime) *exactTime = firstTime;
        first.hitTime = (float)firstTime;
        // 避免先把時間取成 float，導致剛好整公尺的碰撞少算一公尺。
        first.hitDistance = (float)(start + (end - start) * firstTime);
    }
    return first;
}

GameplayObstacleHit GameplayFindFirstObstacleHit(const GameplayMotion *motion,
                                               const BoundingBox *obstacles, int obstacleCount)
{
    return FindFirstObstacleHit(motion, obstacles, obstacleCount, NULL);
}

// 金幣/道具所在里程的地面高度（經玩家模組地面查詢回呼；無回呼時為 0），
// 讓斜坡/高台上的金幣與道具盒跟隨路面高度（玩家盒為絕對高度，在平台上才咬得住）。
static float GroundYForMileage(float x, double mileage)
{
    float viewZ = (float)(gameplay.runDistance - mileage);
    float g = GetPlayerGroundHeight(x, viewZ);
    return isfinite(g) ? g : 0.0f;
}

static BoundingBox CoinBounds(const Coin *coin)
{
    float x = LaneX(coin->lane);
    float z = coin->distance;
    float r = COIN_HALF_SIZE;
    float cy = COIN_HEIGHT + GroundYForMileage(x, coin->distance);
    return (BoundingBox){
        {x - r, cy - r, z - r},
        {x + r, cy + r, z + r}
    };
}

// 貼圖屬於視窗，不能跟著每局 GameplayState 一起清空。
static Texture2D cardFront, cardBack;
static Model studentCard;
static Shader cardFinish;
static Texture2D passFace, passStrap;

void UnloadCampusPassTextures(void)
{
    if (passFace.id) UnloadTexture(passFace);
    if (passStrap.id) UnloadTexture(passStrap);
    passFace = passStrap = (Texture2D){0};
}

bool LoadCampusPassTextures(void)
{
    if (passFace.id && passStrap.id) return true;
    if (!IsWindowReady()) return false;
    passFace = LoadTexture("assets/gameplay/powerups/campus_pass.png");
    if (!passFace.id) return false;
    Image strap = GenImageColor(384,128,(Color){137,13,47,255});
    if (IsImageValid(strap)) {
        ImageDrawRectangle(&strap,0,4,384,4,(Color){215,69,92,255});
        ImageDrawRectangle(&strap,0,119,384,6,(Color){83,5,33,255});
        ImageDrawText(&strap,"NTNU",(384-MeasureText("NTNU",100))/2,14,100,WHITE);
        passStrap = LoadTextureFromImage(strap);
        UnloadImage(strap);
    }
    if (!passStrap.id) {
        UnloadCampusPassTextures();
        return false;
    }
    GenTextureMipmaps(&passFace);
    GenTextureMipmaps(&passStrap);
    SetTextureFilter(passFace,TEXTURE_FILTER_TRILINEAR);
    SetTextureFilter(passStrap,TEXTURE_FILTER_TRILINEAR);
    SetTextureWrap(passFace,TEXTURE_WRAP_CLAMP);
    SetTextureWrap(passStrap,TEXTURE_WRAP_REPEAT);
    return true;
}

static Texture2D LoadCardFace(const char *path, int labelX, int labelY)
{
    Image face = LoadImage(path);
    if (!IsImageValid(face)) return (Texture2D){0};
    // 兩張原圖共用的卡面內框；避開黑底、背面殘邊及縮小取樣時的黑角。
    ImageCrop(&face, (Rectangle){22, 36, 1540, 916});
    for (int y = 0; y < 80; y++) {
        int edge = 80 - (int)sqrtf(6400.0f - (float)((80-y)*(80-y)));
        for (int x = 0; x < edge; x++) {
            ImageDrawPixel(&face, x, y, RAYWHITE);
            ImageDrawPixel(&face, face.width-1-x, y, RAYWHITE);
            ImageDrawPixel(&face, x, face.height-1-y, RAYWHITE);
            ImageDrawPixel(&face, face.width-1-x, face.height-1-y, RAYWHITE);
        }
    }
    // 只標記記憶體中的副本，原檔及校名、卡號等內容保持完整。
    Color navy = {9, 43, 101, 255};
    ImageDrawRectangle(&face, labelX, labelY, 360, 92, navy);
    ImageDrawRectangle(&face, labelX, labelY, 10, 92, SKYBLUE);
    int width = MeasureText("GAME ITEM", 50);
    ImageDrawText(&face, "GAME ITEM", labelX + (370-width)/2, labelY+21, 50, WHITE);
    Texture2D texture = LoadTextureFromImage(face);
    UnloadImage(face);
    if (texture.id) {
        GenTextureMipmaps(&texture);
        SetTextureFilter(texture, TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(texture, TEXTURE_WRAP_CLAMP);
    }
    return texture;
}

// GLB 內嵌兩張獨立卡面；raylib 的 UnloadModel 只釋放網格和材質表。
static void FreeStudentCard(void)
{
    for (int i = 0; i < studentCard.materialCount; i++) {
        MaterialMap *maps = studentCard.materials[i].maps;
        if (!maps) continue;
        Texture2D tex = maps[MATERIAL_MAP_ALBEDO].texture;
        if (tex.id && tex.id != rlGetTextureIdDefault()) UnloadTexture(tex);
    }
    if (studentCard.meshes || studentCard.materials) UnloadModel(studentCard);
    if (cardFinish.id && cardFinish.id != rlGetShaderIdDefault()) UnloadShader(cardFinish);
    studentCard = (Model){0};
    cardFinish = (Shader){0};
}

// raylib 6.2：兩階段只有一段編譯成功時，成對載入不會刪除成功的那段。
// 自行持有兩段，連結成功或失敗都歸還；位置表只在連結成功後建立。
Shader GameplayLoadShader(const char *vs,const char *fs)
{
    Shader s={0};
    if(!FileExists(fs) || (vs && !FileExists(vs))) return s;
    if(!vs){
        s=LoadShader(NULL,fs);
        if(IsShaderValid(s) && s.id!=rlGetShaderIdDefault()) return s;
        if(s.locs && s.locs!=rlGetShaderLocsDefault()) MemFree(s.locs);
        return (Shader){0};
    }
    char *v=LoadFileText(vs),*f=LoadFileText(fs);
    unsigned vertex=v?rlLoadShader(v,RL_VERTEX_SHADER):0;
    unsigned fragment=f?rlLoadShader(f,RL_FRAGMENT_SHADER):0;
    if(v) UnloadFileText(v);
    if(f) UnloadFileText(f);
    if(vertex && fragment) s.id=rlLoadShaderProgramEx(vertex,fragment);
    if(vertex) rlUnloadShader(vertex);
    if(fragment) rlUnloadShader(fragment);
    if(!s.id) return s;
    s.locs=MemAlloc(RL_MAX_SHADER_LOCATIONS*sizeof(int));
    if(!s.locs){
        rlUnloadShaderProgram(s.id);
        return (Shader){0};
    }
    for(int i=0;i<RL_MAX_SHADER_LOCATIONS;i++) s.locs[i]=-1;
    s.locs[SHADER_LOC_VERTEX_POSITION]=GetShaderLocationAttrib(s,"vertexPosition");
    s.locs[SHADER_LOC_VERTEX_NORMAL]=GetShaderLocationAttrib(s,"vertexNormal");
    s.locs[SHADER_LOC_VERTEX_TEXCOORD01]=GetShaderLocationAttrib(s,"vertexTexCoord");
    s.locs[SHADER_LOC_MATRIX_MVP]=GetShaderLocation(s,"mvp");
    s.locs[SHADER_LOC_MATRIX_MODEL]=GetShaderLocation(s,"matModel");
    s.locs[SHADER_LOC_MATRIX_VIEW]=GetShaderLocation(s,"matView");
    s.locs[SHADER_LOC_COLOR_DIFFUSE]=GetShaderLocation(s,"colDiffuse");
    s.locs[SHADER_LOC_MAP_ALBEDO]=GetShaderLocation(s,"texture0");
    return s;
}

static bool LoadStudentCard(void)
{
    const char *path = "assets/gameplay/models/student_id.glb";
    if (!FileExists(path)) return false;
    studentCard = LoadModel(path);
    if (!IsModelValid(studentCard) || studentCard.meshCount != 3) return false;

    int prints = 0;
    for (int i = 0; i < studentCard.meshCount; i++) {
        int index = studentCard.meshMaterial[i];
        Mesh mesh = studentCard.meshes[i];
        if (index < 0 || index >= studentCard.materialCount || !mesh.normals || !mesh.texcoords)
            return false;
        MaterialMap *maps = studentCard.materials[index].maps;
        if (!maps) return false;
        Texture2D *tex = &maps[MATERIAL_MAP_ALBEDO].texture;
        if (!tex->id || tex->id == rlGetTextureIdDefault()) continue;
        if (!IsTextureValid(*tex)) return false;
        GenTextureMipmaps(tex);
        SetTextureFilter(*tex, TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(*tex, TEXTURE_WRAP_CLAMP);
        prints++;
    }
    if (prints != 2) return false;

    // 反光著色器不可用時，仍可用預設著色器顯示雙面貼圖。
    const char *vs = "assets/gameplay/models/student_id.vs";
    const char *fs = "assets/gameplay/models/student_id.fs";
    if (FileExists(vs) && FileExists(fs)) {
        cardFinish = GameplayLoadShader(vs, fs);
        if (IsShaderValid(cardFinish) && cardFinish.id != rlGetShaderIdDefault()) {
            for (int i = 0; i < studentCard.materialCount; i++)
                studentCard.materials[i].shader = cardFinish;
        }
    }
    return true;
}

void UnloadStudentIdTextures(void)
{
    FreeStudentCard();
    if (cardFront.id) UnloadTexture(cardFront);
    if (cardBack.id) UnloadTexture(cardBack);
    cardFront = cardBack = (Texture2D){0};
}

bool LoadStudentIdTextures(void)
{
    if (studentCard.meshCount || (cardFront.id && cardBack.id)) return true;
    if (!IsWindowReady()) return false;
    if (LoadStudentCard()) return true;
    FreeStudentCard();
    cardFront = LoadCardFace("assets/gameplay/powerups/student_id_front.png", 1140, 52);
    cardBack = LoadCardFace("assets/gameplay/powerups/student_id_back.png", 1110, 776);
    if (cardFront.id && cardBack.id) return true;
    UnloadStudentIdTextures();
    return false;
}

#define CARD_HALF_WIDTH 0.77f
#define CARD_HALF_HEIGHT 0.458f
#define CARD_HALF_DEPTH 0.026f
#define CARD_POINTS 36

// 四個圓角各取九點，正反面與側邊共用輪廓。
static Vector2 CardPoint(int i)
{
    int corner = (i % CARD_POINTS)/9;
    float angle = ((float)corner + (float)(i%9)/8.0f)*PI/2;
    float x = corner == 0 || corner == 3 ? 1 : -1;
    float y = corner < 2 ? 1 : -1;
    return (Vector2){x*(CARD_HALF_WIDTH-0.08f) + 0.08f*cosf(angle),
                     y*(CARD_HALF_HEIGHT-0.08f) + 0.08f*sinf(angle)};
}

static void CardVertex(Vector2 p)
{
    rlTexCoord2f(0.5f + p.x/(2*CARD_HALF_WIDTH), 0.5f - p.y/(2*CARD_HALF_HEIGHT));
    rlVertex3f(p.x, p.y, CARD_HALF_DEPTH);
}

static void DrawCardFace(Texture2D face)
{
    rlSetTexture(face.id);
    rlBegin(RL_TRIANGLES);
    rlColor4ub(255, 255, 255, 255);
    for (int i = 0; i < CARD_POINTS; i++) {
        CardVertex((Vector2){0, 0});
        CardVertex(CardPoint(i));
        CardVertex(CardPoint(i+1));
    }
    rlEnd();
    rlSetTexture(0);
}

static void DrawItemRing(float pulse, GameplayItemType type)
{
    // 同心色帶由各道具的光暈漸變至高亮環心。
    const float radius[] = {0.24f, 0.48f, 0.55f, 0.58f, 0.64f, 0.82f};
    const Color blue[] = {{0,80,255,0}, {0,100,255,95}, {20,189,255,245},
                            {175,250,255,255}, {0,108,255,110}, {0,60,255,0}};
    const Color violet[] = {{72,0,255,0}, {125,35,255,115}, {190,83,255,245},
                            {255,213,255,255}, {139,47,255,130}, {97,0,255,0}};
    const Color amber[] = {{255,72,0,0}, {255,82,0,115}, {255,166,0,245},
                           {255,252,176,255}, {255,103,0,135}, {255,45,0,0}};
    const Color gold[] = {{255,170,0,0}, {255,173,0,100}, {255,219,28,245},
                          {255,255,206,255}, {255,192,0,137}, {255,165,0,0}};
    const Color green[] = {{0,161,91,0}, {0,211,115,105}, {15,255,152,245},
                           {199,255,221,255}, {0,226,128,135}, {0,164,104,0}};
    const Color *colors = blue;
    if (type == ITEM_CREDIT_MAGNET) colors = violet;
    if (type == ITEM_ENERGY_DRINK) colors = amber;
    if (type == ITEM_PERFECT_EXAM || type == ITEM_SCHOLARSHIP) colors = gold;
    if (type == ITEM_CAMPUS_PASS) colors = green;
    rlBegin(RL_QUADS);
    for (int i = 0; i < 64; i++) {
        for (int j = 0; j < 5; j++) {
            for (int k = 0; k < 4; k++) {
                int band = j + k/2;
                float angle = (float)(i + (k == 1 || k == 2))*PI/32;
                float r = radius[band]*pulse;
                Color c = colors[band];
                rlColor4ub(c.r, c.g, c.b, c.a);
                rlVertex3f(r*cosf(angle), 0.025f, r*sinf(angle));
            }
        }
    }
    rlEnd();
}

static void BeginFloatingItem(float x, float z, GameplayItemType type)
{
    float angle = (float)gameplay.itemTime*60;
    float wave = sinf(angle*DEG2RAD*3);
    rlPushMatrix();
    rlTranslatef(x, 0, z);
    DrawItemRing(1 + 0.045f*wave, type);
    rlTranslatef(0, ITEM_HEIGHT + 0.10f*wave, 0);
    rlRotatef(angle, 0, 1, 0);
}

static void DrawStudentId(float x, float z)
{
    BeginFloatingItem(x, z, ITEM_STUDENT_ID);
    if (studentCard.meshCount) {
        DrawModel(studentCard, Vector3Zero(), 1, WHITE);
        rlPopMatrix();
        return;
    }
    rlBegin(RL_QUADS);
    rlColor4ub(128, 175, 220, 255);
    for (int i = 0; i < CARD_POINTS; i++) {
        Vector2 a = CardPoint(i), b = CardPoint(i+1);
        rlVertex3f(a.x, a.y, CARD_HALF_DEPTH);
        rlVertex3f(a.x, a.y, -CARD_HALF_DEPTH);
        rlVertex3f(b.x, b.y, -CARD_HALF_DEPTH);
        rlVertex3f(b.x, b.y, CARD_HALF_DEPTH);
    }
    rlEnd();
    DrawCardFace(cardFront);
    rlRotatef(180, 0, 1, 0);  // 從背面看仍由左至右閱讀
    DrawCardFace(cardBack);
    rlPopMatrix();
}

void DrawStudentIdShield(const Game *game, BoundingBox playerBox, Vector3 cameraPosition)
{
    if (!game || game->state == GAME_MENU || gameplay.remaining[ITEM_STUDENT_ID] <= 0 ||
        !ValidBox(playerBox)) return;
    Vector3 center = Vector3Lerp(playerBox.min, playerBox.max, 0.5f);
    float radius = Vector3Distance(center, playerBox.max) + 0.09f;
    float pulse = 0.5f + 0.5f*sinf((float)gameplay.itemTime*PI*2);
    // 正面透明，掠射角逐漸變亮，讓球體輪廓與角色都清楚可見。
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    rlBegin(RL_QUADS);
    for (int y = 0; y < 32; y++) {
        for (int x = 0; x < 64; x++) {
            for (int k = 0; k < 4; k++) {
                float lat = (float)(y - 16 + (k == 1 || k == 2))*PI/32;
                float lon = (float)(x + k/2)*PI/32;
                Vector3 normal = {cosf(lat)*cosf(lon), sinf(lat), cosf(lat)*sinf(lon)};
                Vector3 p = Vector3Add(center, Vector3Scale(normal, radius));
                Vector3 view = Vector3Normalize(Vector3Subtract(cameraPosition, p));
                float rim = 1 - Clamp(Vector3DotProduct(normal, view), 0, 1);
                rim *= rim;
                rlColor4ub(28, (unsigned char)(121 + 105*rim), 255,
                           (unsigned char)(38 + 12*pulse + 183*rim));
                rlVertex3f(p.x, p.y, p.z);
            }
        }
    }
    rlEnd();
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
}

// 沿左臂、下半圓、右臂掃過八角截面。倒角與兩極各自使用不同的反光色帶。
static void DrawMagnetBody(void)
{
    const float radial[] = {.60f,.36f,.325f,.325f,.36f,.60f,.635f,.635f};
    const float depth[] = {.15f,.15f,.115f,-.115f,-.15f,-.15f,-.115f,.115f};
    const Color red[] = {{251,36,52,255},{179,8,36,255},{118,6,34,255},{193,12,36,255},
                         {243,26,48,255},{255,99,88,255},{161,8,40,255},{255,115,101,255}};
    const Color silver[] = {{222,238,255,255},{144,174,206,255},{88,115,151,255},{171,198,224,255},
                            {210,226,248,255},{255,255,255,255},{124,155,193,255},{255,255,255,255}};
    Vector3 previous[8], current[8];
    for (int i = 0; i <= 36; i++) {
        float angle = PI + Clamp((float)i-2, 0, 32)*PI/32;
        float height = (i == 0 || i == 36) ? .62f : (i == 1 || i == 35) ? .335f : 0;
        for (int j = 0; j < 8; j++) {
            current[j] = (Vector3){radial[j]*cosf(angle), height + radial[j]*sinf(angle), depth[j]};
        }
        if (i > 0) {
            bool pole = i == 1 || i == 36;
            rlBegin(RL_QUADS);
            for (int j = 0; j < 8; j++) {
                int next = (j+1)%8;
                Color c = pole ? silver[j] : red[j];
                Vector3 face[] = {previous[j], current[j], current[next], previous[next]};
                for (int k = 0; k < 4; k++) {
                    Color shade = c;
                    if (pole && (j == 0 || j == 4) && k >= 2) shade = silver[1];
                    rlColor4ub(shade.r, shade.g, shade.b, 255);
                    rlVertex3f(face[k].x, face[k].y, face[k].z);
                }
            }
            rlEnd();
        }
        if (i == 0 || i == 36) {
            for (int j = 1; j < 7; j++) {
                int a = i == 0 ? j : j+1;
                int b = i == 0 ? j+1 : j;
                DrawTriangle3D(current[0], current[a], current[b], WHITE);
            }
        }
        for (int j = 0; j < 8; j++) previous[j] = current[j];
    }
}

// 以筆畫座標畫出「學分」，兩面各自正向閱讀，不依賴系統中文字型。
static void DrawCreditLabel(void)
{
    static const int strokes[][4] = {
        {5,1,2,2},{2,2,2,8},{2,5,5,5},{2,8,14,8},
        {6,1,10,4},{10,1,6,4},{6,5,9,7},{10,5,7,7},
        {11,2,14,2},{14,2,14,8},{11,5,14,5},
        {1,10,1,8},{1,8,15,8},{15,8,15,10},
        {5,10,11,10},{11,10,8,12},{8,12,8,15},{8,15,6,15},{2,12,14,12},
        {23,1,21,5},{21,5,18,8},{27,1,30,5},{30,5,33,7},
        {21,7,30,7},{30,7,29,15},{29,15,26,15},{24,7,23,12},{23,12,19,15}
    };
    rlBegin(RL_QUADS);
    rlColor4ub(255, 240, 161, 255);
    for (size_t i = 0; i < sizeof strokes/sizeof strokes[0]; i++) {
        const int *s = strokes[i];
        Vector2 a = {(float)s[0]-17, 8-(float)s[1]}, b = {(float)s[2]-17, 8-(float)s[3]};
        Vector2 d = Vector2Scale(Vector2Normalize(Vector2Subtract(b,a)), .59f);
        Vector2 n = {-d.y,d.x};
        a = Vector2Subtract(a,d);
        b = Vector2Add(b,d);
        Vector2 quad[] = {Vector2Subtract(a,n), Vector2Subtract(b,n), Vector2Add(b,n), Vector2Add(a,n)};
        for (int j = 0; j < 4; j++) rlVertex3f(quad[j].x*.016f, -.15f+quad[j].y*.016f, .186f);
    }
    rlEnd();
}

static void DrawCreditMagnet(float x, float z)
{
    BeginFloatingItem(x, z, ITEM_CREDIT_MAGNET);
    DrawMagnetBody();
    DrawCube((Vector3){0,-.15f,0}, .69f,.335f,.35f, (Color){34,20,75,255});
    for (int side = -1; side <= 1; side += 2) {
        DrawCube((Vector3){0,-.15f,.178f*(float)side}, .69f,.335f,.008f, (Color){255,186,64,255});
        DrawCube((Vector3){0,-.15f,.183f*(float)side}, .656f,.30f,.004f, (Color){34,20,75,255});
    }
    DrawCreditLabel();
    rlRotatef(180,0,1,0);
    DrawCreditLabel();
    // 以模擬時間變化折點，兩端固定在銀色磁極上。
    float phase = (float)gameplay.itemTime*PI*6;
    Vector3 arc[10];
    for (int i = 0; i < 10; i++) {
        float t = (float)i/9;
        float offset = (i == 0 || i == 9) ? 0 : (i%2 ? .065f : -.065f) + .055f*sinf(phase+17*t);
        arc[i] = (Vector3){-.34f+.68f*t, .48f+offset, .04f*sinf(phase+9*t)};
    }
    const Color glow[] = {{180,252,255,255},{10,156,255,185},{12,71,255,105}};
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    for (int layer = 0; layer < 3; layer++) {
        float r = .012f*(float)(1 << layer);
        for (int i = 0; i < 9; i++) DrawCylinderEx(arc[i], arc[i+1], r,r,8,glow[layer]);
    }
    EndBlendMode();
    rlEnableDepthMask();
    rlPopMatrix();
}

static Vector3 FlightPoint(Vector3 start, float t)
{
    Vector3 p = Vector3Lerp(start, gameplay.effectCenter, t*t);
    p.y += .65f*sinf(PI*t);
    return p;
}

static void DrawMagnetEffects(void)
{
    for (int i = 0; i < gameplay.flightCount; i++) {
        CoinFlight flight = gameplay.flights[i];
        float t = (float)(flight.age/COIN_FLIGHT_SECONDS);
        Vector3 p = FlightPoint(flight.origin,t);
        float r = COIN_RADIUS*(1-.85f*t);
        Vector3 axis = {.04f*sinf(PI*t),0,.04f*cosf(PI*t)};
        DrawCylinderEx(Vector3Subtract(p,axis),Vector3Add(p,axis),r,r,24,GOLD);
        for (int j = 1; j <= 7; j++) {
            float u = t-.04f*(float)j;
            if (u <= 0) break;
            DrawSphereEx(FlightPoint(flight.origin,u), r*.05f*(float)(8-j), 4,8,
                         Fade(YELLOW,1-(float)j/8));
        }
    }
    if (gameplay.remaining[ITEM_CREDIT_MAGNET] <= 0) return;
    // 雙面光帶保留場景深度測試，避免透明邊緣遮掉後方的波紋或護盾。
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    rlPushMatrix();
    rlTranslatef(gameplay.effectCenter.x, gameplay.effectCenter.y, gameplay.effectCenter.z);
    for (int i = 0; i < 3; i++) {
        float t = fmodf((float)gameplay.itemTime + (float)i/3, 1);
        float radius = .52f + 1.15f*t;
        Color color = ColorLerp((Color){35,185,255,255}, (Color){194,58,255,255}, t);
        rlBegin(RL_QUADS);
        for (int j = 0; j < 64; j++) {
            for (int k = 0; k < 4; k++) {
                float angle = (float)(j + (k == 1 || k == 2))*PI/32;
                float y = -.6f + 1.32f*t + .16f*sinf(angle+PI*t) + (k < 2 ? .09f : 0);
                rlColor4ub(color.r,color.g,color.b,(unsigned char)((k < 2 ? 255 : 0)*sinf(t*PI)));
                rlVertex3f(radius*cosf(angle), y, radius*sinf(angle));
            }
        }
        rlEnd();
    }
    rlPopMatrix();
    EndBlendMode();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

#define CAN_RADIUS 0.345f

// 罐身以角度和高度定位，讓印刷圖案貼合圓面。高光固定在場景方向。
static void CanVertex(float angle, float y, float radius, Color color)
{
    float light = angle + (float)gameplay.itemTime*PI/3;
    float highlight = powf(fmaxf(0, cosf(light+.66f)), 90)
                    + .55f*powf(fmaxf(0, cosf(light-1.10f)), 45);
    float shade = .78f + .22f*cosf(light+.42f);
    Color base = ColorTint(color, (Color){(unsigned char)(255*shade), (unsigned char)(255*shade),
                                        (unsigned char)(255*shade), 255});
    Color c = ColorLerp(base, WHITE, highlight*(color.b > 100 ? .68f : .22f));
    rlColor4ub(c.r,c.g,c.b,255);
    rlVertex3f(radius*sinf(angle), y, radius*cosf(angle));
}

// 邊界由下往上排列，半徑變化形成罐底、收肩、捲邊與凹入的罐蓋。
static void DrawCanBody(void)
{
    static const struct { float y, radius; Color color; } profile[] = {
        {-.64f,0,{87,98,111,255}}, {-.64f,.286f,{120,133,146,255}},
        {-.63f,.304f,{249,252,255,255}}, {-.606f,.305f,{131,147,164,255}},
        {-.565f,.337f,{255,106,10,255}}, {-.53f,CAN_RADIUS,{255,133,11,255}},
        {-.45f,CAN_RADIUS,{255,84,0,255}}, {-.449f,CAN_RADIUS,{23,25,33,255}},
        {.445f,CAN_RADIUS,{13,15,24,255}}, {.446f,CAN_RADIUS,{255,126,0,255}},
        {.52f,CAN_RADIUS,{255,77,0,255}}, {.555f,.336f,{255,155,29,255}},
        {.599f,.295f,{162,57,8,255}}, {.612f,.295f,{104,120,137,255}},
        {.619f,.31f,{245,251,255,255}}, {.644f,.31f,{162,176,195,255}},
        {.653f,.305f,{255,255,255,255}}, {.653f,.284f,{204,216,228,255}},
        {.628f,.277f,{72,87,108,255}}, {.628f,.25f,{196,209,223,255}},
        {.636f,.236f,{216,227,238,255}}, {.636f,0,{139,153,174,255}}
    };
    rlBegin(RL_QUADS);
    for (int i = 0; i < 64; i++) {
        for (size_t j = 1; j < sizeof profile/sizeof profile[0]; j++) {
            for (int k = 0; k < 4; k++) {
                size_t row = k < 2 ? j-1 : j;
                float a = (float)(i + (k == 1 || k == 2))*PI/32;
                CanVertex(a, profile[row].y, profile[row].radius, profile[row].color);
            }
        }
    }
    rlEnd();

    // 壓痕、鉚釘與凸起的橢圓拉環。
    rlPushMatrix();
    rlTranslatef(0,.638f,.123f);
    rlScalef(1,.035f,.75f);
    DrawSphereEx(Vector3Zero(),.098f,8,24,(Color){61,74,91,255});
    rlPopMatrix();
    DrawCube((Vector3){0,.65f,0},.078f,.017f,.105f,LIGHTGRAY);
    DrawCylinder((Vector3){0,.659f,0},.024f,.024f,.008f,16,WHITE);
    Vector3 last = {.063f,.663f,-.101f};
    for (int i = 1; i <= 24; i++) {
        float a = (float)i*PI/12;
        Vector3 next = {.063f*cosf(a),.663f,-.101f+.076f*sinf(a)};
        DrawCylinderEx(last,next,.016f,.016f,8,i <= 12 ? WHITE : LIGHTGRAY);
        last = next;
    }
}

// 寬度和斜邊的角度變化都要細分，避免閃電與斜紋的弦穿入罐身。
static void CanPrint(float bottom, float top, float left, float right,
                     float upperLeft, float upperRight, Color color)
{
    int cols = 1 + (int)(fmaxf(right-left,upperRight-upperLeft)*11);
    int rows = 1 + (int)(fmaxf(fabsf(upperLeft-left),fabsf(upperRight-right))*11);
    for (int j = 0; j < rows; j++) {
        for (int i = 0; i < cols; i++) {
            for (int k = 0; k < 4; k++) {
                float u = (float)(i + (k == 1 || k == 2))/(float)cols;
                float v = (float)(j + k/2)/(float)rows;
                float a = Lerp(Lerp(left,right,u), Lerp(upperLeft,upperRight,u), v);
                CanVertex(a,Lerp(bottom,top,v),CAN_RADIUS+.002f,color);
            }
        }
    }
}

static void DrawCanPrint(void)
{
    // ENERGY 的斜體點陣，每列五位元。前後印刷相同，側邊加橘色斜紋。
    static const unsigned char letters[6][7] = {
        {31,16,16,30,16,16,31}, {17,25,25,21,19,19,17}, {31,16,16,30,16,16,31},
        {30,17,17,30,20,18,17}, {15,16,16,23,17,17,15}, {17,17,10,4,4,4,4}
    };
    const Color orange = {255,100,0,255}, yellow = {255,220,24,255};
    rlBegin(RL_QUADS);
    for (int side = 0; side < 2; side++) {
        float a = (float)side*PI;
        CanPrint(-.448f,.445f,a+1.10f,a+1.50f,a+1.58f,a+1.98f,orange);
        CanPrint(-.448f,.445f,a+1.56f,a+1.65f,a+2.04f,a+2.13f,yellow);
        CanPrint(.102f,.40f,a-.50f,a-.02f,a-.035f,a+.43f,yellow);
        CanPrint(.027f,.102f,a-.61f,a+.40f,a-.50f,a+.53f,yellow);
        CanPrint(-.175f,.027f,a-.33f,a-.33f,a-.045f,a+.40f,yellow);
        for (int letter = 0; letter < 6; letter++) {
            for (int row = 0; row < 7; row++) {
                for (int col = 0; col < 5; col++) {
                    if (!(letters[letter][row] & (16 >> col))) continue;
                    float x = a + ((float)(6*letter+col)-17.5f)*.056f + (float)(3-row)*.009f;
                    float y = -.35f + (float)(6-row)*.02f;
                    CanPrint(y,y+.02f,x,x+.056f,x+.009f,x+.065f,WHITE);
                }
            }
        }
        CanPrint(-.404f,-.382f,a-.78f,a+.76f,a-.75f,a+.79f,orange);
    }
    rlEnd();
}

static void DrawEnergyDrink(float x, float z)
{
    BeginFloatingItem(x,z,ITEM_ENERGY_DRINK);
    DrawCanBody();
    DrawCanPrint();
    rlPopMatrix();

    // 只從共用動畫相位取樣，不使用生成道具或金幣的亂數。
    float time = (float)gameplay.itemTime;
    float y = ITEM_HEIGHT + .10f*sinf(PI*time);
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    for (int i = 0; i < 12; i++) {
        float t = fmodf(time + (float)i*.381f,1);
        float angle = (float)i*2.4f + t*PI;
        Vector3 spark = {x+.51f*cosf(angle), y-.79f+1.55f*t, z+.51f*sinf(angle)};
        DrawSphereEx(spark,.023f*sinf(t*PI),4,6,i%2 ? GOLD : ORANGE);
    }
    for (int side = -1; side <= 1; side += 2) {
        float phase = time*PI*4 + (float)side;
        Vector3 p = {x+.49f*(float)side,y+.30f*sinf(phase)+.17f,z};
        for (int i = 0; i < 3; i++) {
            Vector3 q = Vector3Add(p,(Vector3){(i == 1 ? .117f : -.092f)*(float)side,-.11f,.03f});
            DrawCylinderEx(p,q,.026f,.026f,6,(Color){255,73,0,85});
            DrawCylinderEx(p,q,.009f,.009f,6,GOLD);
            p = q;
        }
    }
    EndBlendMode();
    rlEnableDepthMask();
}

// +Z 為跑者後方。光帶只分布在兩側，末端收細並淡出，保留中央視野。
static void SpeedRibbon(Vector3 p, float length, float width, float spread, Color color)
{
    rlBegin(RL_QUADS);
    float sign = spread < 0 ? -1 : 1;
    for (int edge = -1; edge <= 1; edge += 2) {
        for (int i = 0; i < 4; i++) {
            bool tail = i == 1 || i == 2;
            float w = i < 2 ? 0 : (float)edge*width*(tail ? .1f : 1);
            rlColor4ub(color.r,color.g,color.b, i == 0 ? color.a : 0);
            rlVertex3f(p.x+(tail ? spread : 0)+w, p.y-sign*w*.48f, p.z+(tail ? length : 0));
        }
    }
    rlEnd();
}

static void DrawSpeedEffects(void)
{
    if (gameplay.remaining[ITEM_ENERGY_DRINK] <= 0) return;
    float time = (float)gameplay.itemTime;
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    for (int side = -1; side <= 1; side += 2) {
        float sign = (float)side;
        for (int j = 0; j < 3; j++) {
            float h = (float)j*.19f;
            Vector3 p = Vector3Add(gameplay.effectCenter,(Vector3){sign*(.44f+h*.26f),h-.39f,.12f});
            float length = 2.12f - h + .16f*sinf(time*PI*4 + h*13);
            SpeedRibbon(p,length,.14f,sign*.19f,(Color){255,69,0,142});
            SpeedRibbon(p,length,.045f,sign*.19f,(Color){255,190,28,250});
        }
        for (int i = 0; i < 16; i++) {
            float t = fmodf(time*2 + (float)i*.618f + sign*.12f + 1,1);
            float fade = sinf(t*PI);
            Vector3 offset = {sign*(.6f+.14f*(float)(i%4)+.31f*t),
                              -.31f+.15f*(float)((i*7)%8), -.35f+2.1f*t};
            Vector3 p = Vector3Add(gameplay.effectCenter,offset);
            if (i < 8) {
                SpeedRibbon(p,.86f,.022f,sign*.18f,Fade(GOLD,fade));
                SpeedRibbon(p,1.02f,.052f,sign*.18f,Fade(ORANGE,.42f*fade));
            } else {
                DrawSphereEx(p,.034f*fade,4,6,i%2 ? GOLD : ORANGE);
            }
        }
    }
    EndBlendMode();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

// 紙面與筆畫共用同一條曲線。背面轉 180 度後反轉曲率，字仍由左至右。
#define EXAM_WIDTH .98f
#define EXAM_HEIGHT 1.34f
#define EXAM_HALF_DEPTH .014f

static float PaperBend(float y)
{
    return .21f*y*y + .038f*sinf(5*y);
}

static void PaperVertex(float x, float y, float face, float depth)
{
    rlVertex3f(x,y,face*PaperBend(y)+depth);
}

static void DrawPaper(void)
{
    const float w = EXAM_WIDTH/2, d = EXAM_HALF_DEPTH;
    rlBegin(RL_QUADS);
    for (int i = 0; i < 32; i++) {
        float y = EXAM_HEIGHT*((float)i/32-.5f), next = y+EXAM_HEIGHT/32;
        unsigned char light = (unsigned char)(243 + 10*cosf(6*y));
        rlColor4ub(light,light,255,255);
        PaperVertex(-w,y,1,d); PaperVertex(w,y,1,d);
        PaperVertex(w,next,1,d); PaperVertex(-w,next,1,d);
        PaperVertex(w,y,1,-d); PaperVertex(-w,y,1,-d);
        PaperVertex(-w,next,1,-d); PaperVertex(w,next,1,-d);
        rlColor4ub(172,186,209,255);
        for (int side = -1; side <= 1; side += 2) {
            float x = w*(float)side, z = d*(float)side;
            PaperVertex(x,y,1,z); PaperVertex(x,y,1,-z);
            PaperVertex(x,next,1,-z); PaperVertex(x,next,1,z);
        }
    }
    for (int side = -1; side <= 1; side += 2) {
        float y = EXAM_HEIGHT*.5f*(float)side, z = d*(float)side;
        PaperVertex(-w,y,1,z); PaperVertex(w,y,1,z);
        PaperVertex(w,y,1,-z); PaperVertex(-w,y,1,-z);
    }
    rlEnd();
}

// 將筆畫按高度分段，避免長線在彎曲處穿入紙面。face=0 用於浮空的計分標記。
static void InkLine(float face, float x, float y, float endX, float endY, float width)
{
    Vector2 start = {x,y}, end = {endX,endY};
    Vector2 step = Vector2Scale(Vector2Normalize(Vector2Subtract(end,start)),width*.5f);
    Vector2 normal = {-step.y,step.x};
    start = Vector2Subtract(start,step);
    end = Vector2Add(end,step);
    int count = 1 + (int)(fabsf(endY-y)*20);
    for (int i = 0; i < count; i++) {
        for (int k = 0; k < 4; k++) {
            float t = (float)(i+(k == 1 || k == 2))/(float)count;
            Vector2 p = Vector2Lerp(start,end,t);
            p = k < 2 ? Vector2Subtract(p,normal) : Vector2Add(p,normal);
            PaperVertex(p.x,p.y,face,EXAM_HALF_DEPTH+.002f);
        }
    }
}

static void ExamEquation(float face, float y, const char *text)
{
    // 七段數字及運算符號，避免載入額外字型。
    const unsigned char digits[] = {63,6,91,79,102,109,125,7,127,111};
    const int lines[][4] = {{0,2,1,2},{1,2,1,1},{1,1,1,0},{0,0,1,0},
                            {0,0,0,1},{0,1,0,2},{0,1,1,1}};
    for (float x = -.37f; *text; text++, x += .074f) {
        if (*text >= '0' && *text <= '9') {
            for (int j = 0; j < 7; j++) {
                if (!(digits[*text-'0'] & (1 << j))) continue;
                const int *l = lines[j];
                InkLine(face,x+.036f*(float)l[0],y+.036f*(float)l[1],
                        x+.036f*(float)l[2],y+.036f*(float)l[3],.009f);
            }
        } else if (*text == '=') {
            InkLine(face,x,y+.023f,x+.043f,y+.023f,.009f);
            InkLine(face,x,y+.049f,x+.043f,y+.049f,.009f);
        } else {
            InkLine(face,x,y+.036f,x+.043f,y+.036f,.009f);
            if (*text == '+') InkLine(face,x+.021f,y+.014f,x+.021f,y+.058f,.009f);
        }
    }
}

static void DrawExamFace(float face)
{
    const char *front[] = {"12+8=20","35-9=26","27+4=31"};
    const char *back[] = {"21-7=14","18+6=24","42-5=37"};
    rlBegin(RL_QUADS);
    rlColor4ub(36,53,84,255);
    InkLine(face,-.39f,.555f,-.17f,.555f,.035f);
    InkLine(face,-.39f,.485f,-.12f,.485f,.012f);
    InkLine(face,-.39f,.426f,-.22f,.426f,.012f);
    // 斜寫的紅色 100 與雙底線。
    rlColor4ub(224,19,47,255);
    InkLine(face,-.044f,.47f,.023f,.536f,.033f);
    InkLine(face,.023f,.536f,-.006f,.302f,.036f);
    for (int digit = 0; digit < 2; digit++) {
        float cx = .134f+.187f*(float)digit, cy = .441f+.03f*(float)digit;
        Vector2 last = {cx+.069f,cy};
        for (int j = 1; j <= 24; j++) {
            float a = (float)j*PI/12;
            Vector2 p = {cx+.069f*cosf(a)+.019f*sinf(a),cy+.115f*sinf(a)};
            InkLine(face,last.x,last.y,p.x,p.y,.032f);
            last = p;
        }
    }
    InkLine(face,-.065f,.234f,.405f,.29f,.018f);
    InkLine(face,.08f,.209f,.34f,.24f,.011f);
    for (int i = 0; i < 3; i++) {
        float y = .047f-(float)i*.238f;
        rlColor4ub(49,68,100,255);
        ExamEquation(face,y,face > 0 ? front[i] : back[i]);
        rlColor4ub(152,167,193,255);
        InkLine(face,-.398f,y-.062f,.39f,y-.062f,.008f);
        rlColor4ub(226,23,49,255);
        InkLine(face,.217f,y+.036f,.272f,y-.018f,.025f);
        InkLine(face,.272f,y-.018f,.396f,y+.116f,.025f);
    }
    rlEnd();
}

// 四芒星的外角逐漸透明，中心保留金白色亮點。
static void DrawGoldStar(Vector3 center, float size)
{
    rlBegin(RL_TRIANGLES);
    for (int i = 0; i < 8; i++) {
        rlColor4ub(255,255,198,255);
        rlVertex3f(center.x,center.y,center.z);
        for (int j = i; j <= i+1; j++) {
            float a = (float)j*PI/4;
            float r = size*(j%2 ? .28f : 1);
            rlColor4ub(255,197,23,j%2 ? 230 : 60);
            rlVertex3f(center.x+r*cosf(a),center.y+1.23f*r*sinf(a),center.z);
        }
    }
    rlEnd();
}

static void DrawExamStars(Vector3 center, bool collected)
{
    float time = (float)gameplay.itemTime;
    int count = collected ? 22 : 12;
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    for (int i = 0; i < count; i++) {
        // 高度與方位採不同間距，避免最亮的星光聚集在同一側。
        float t = fmodf(time+(float)i*.217f,1);
        float a = time*PI + (float)i*2.4f;
        float radius = collected ? .82f+.12f*(float)(i%4) : .68f;
        Vector3 offset = {radius*cosf(a),(t-.5f)*(collected ? 2.05f : 1.62f),radius*sinf(a)};
        DrawGoldStar(Vector3Add(center,offset),(.065f+.021f*(float)(i%3))*sinf(t*PI));
    }
    EndBlendMode();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

static void DrawPerfectExam(float x, float z)
{
    BeginFloatingItem(x,z,ITEM_PERFECT_EXAM);
    DrawPaper();
    DrawExamFace(1);
    rlRotatef(180,0,1,0);
    DrawExamFace(-1);
    rlPopMatrix();
    float y = ITEM_HEIGHT + .10f*sinf((float)gameplay.itemTime*PI);
    DrawExamStars((Vector3){x,y,z},false);
}

static void DrawExamLabel(Vector3 p,float pulse)
{
    // ×2 放在角色右上方，避開中央跑道與護盾；深色外框讓亮背景也能辨讀。
    rlPushMatrix();
    rlTranslatef(p.x+.88f,p.y+.93f+.06f*pulse,p.z+.18f);
    rlRotatef(8,0,0,1);
    rlBegin(RL_QUADS);
    for (int layer = 0; layer < 2; layer++) {
        float w = layer == 0 ? .079f : .055f;
        if (layer == 0) rlColor4ub(119,65,3,255);
        else rlColor4ub(255,223,46,255);
        InkLine(0,-.246f,-.078f,-.101f,.078f,w);
        InkLine(0,-.246f,.078f,-.101f,-.078f,w);
        InkLine(0,.017f,.136f,.21f,.136f,w);
        InkLine(0,.21f,.136f,.21f,.043f,w);
        InkLine(0,.20f,.037f,.027f,-.063f,w);
        InkLine(0,.017f,-.069f,.017f,-.136f,w);
        InkLine(0,.017f,-.136f,.21f,-.136f,w);
        rlTranslatef(0,0,.004f);
    }
    rlEnd();
    rlPopMatrix();
}

// 從扣環向上彎至掛繩頂點，左右兩股在頂端接合，前後略有起伏。
static void DrawExamEffects(void)
{
    if (gameplay.remaining[ITEM_PERFECT_EXAM] <= 0) return;
    DrawExamStars(gameplay.effectCenter,true);
    DrawExamLabel(gameplay.effectCenter,sinf((float)gameplay.itemTime*PI*2));
}

static Vector3 StrapPath(float t, float side)
{
    float u = 1-t;
    return (Vector3){side*(.04f*u*u*u + .66f*u*u*t + 1.48f*u*t*t),
                     .39f*u*u*u + 1.86f*u*u*t + 1.12f*(3*u*t*t + t*t*t),
                     side*.085f*sinf(PI*t) - .1f*t};
}

static void DrawLanyard(void)
{
    // 截面四角按順序連成織帶，反面的字樣另行翻轉 UV。
    rlSetTexture(passStrap.id);
    rlBegin(RL_QUADS);
    for (int arm = -1; arm <= 1; arm += 2) {
        float side = (float)arm;
        Vector3 prev[4], last = StrapPath(0,side);
        // 每股弧長約一公尺，排入兩組完整印字，將接縫留在字間空白。
        float u = -.04f;
        for (int i = 0; i <= 40; i++) {
            float t = (float)i/40;
            Vector3 p = StrapPath(t,side);
            Vector3 dir = Vector3Subtract(StrapPath(t+.001f,side),StrapPath(t-.001f,side));
            Vector3 offset = Vector3Scale(Vector3Normalize((Vector3){-dir.y,dir.x,0}),.074f);
            Vector3 edge[4] = {Vector3Subtract(p,offset),Vector3Add(p,offset),
                               Vector3Add(p,offset),Vector3Subtract(p,offset)};
            for (int j = 0; j < 4; j++) edge[j].z += j < 2 ? .015f : -.015f;
            float next = u + Vector3Distance(last,p)/.49f;
            if (i > 0) {
                for (int j = 0; j < 4; j++) {
                    bool face = j%2 == 0;
                    unsigned char light = face ? (unsigned char)(219+35*sinf(PI*t)) : 142;
                    rlColor4ub(light,light,light,255);
                    for (int k = 0; k < 4; k++) {
                        int index = (j+k/2)%4;
                        bool end = k == 1 || k == 2;
                        Vector3 v = end ? edge[index] : prev[index];
                        rlTexCoord2f(end ? next : u,face && k < 2 ? 1 : 0);
                        rlVertex3f(v.x,v.y,v.z);
                    }
                }
            }
            for (int j = 0; j < 4; j++) prev[j] = edge[j];
            last = p;
            u = next;
        }
    }
    rlEnd();
    rlSetTexture(0);
    // 銀色壓扣、活動圓環與卡套夾頭。
    Color silver = {182,203,222,255};
    DrawCube((Vector3){0,.40f,0},.19f,.09f,.09f,silver);
    DrawCube((Vector3){0,.423f,0},.196f,.019f,.095f,WHITE);
    DrawCube((Vector3){0,.355f,0},.088f,.044f,.074f,GRAY);
    DrawCube((Vector3){0,.366f,0},.19f,.013f,.094f,(Color){105,125,152,255});
    Vector3 last = {.072f,.286f,0};
    for (int i = 1; i <= 24; i++) {
        float a = PI*(float)i/12;
        Vector3 p = {.072f*cosf(a),.286f+.077f*sinf(a),.022f*sinf(a)};
        DrawCylinderEx(last,p,.019f,.019f,8,ColorLerp(silver,WHITE,.5f+.5f*cosf(a*3)));
        last = p;
    }
    DrawCube((Vector3){0,.188f,0},.145f,.098f,.106f,silver);
    DrawCube((Vector3){0,.211f,0},.15f,.015f,.11f,WHITE);
    for (int side = -1; side <= 1; side += 2) {
        DrawSphereEx((Vector3){0,.177f,.052f*(float)side},.017f,6,12,(Color){95,115,137,255});
    }
}

static void DrawPassSleeve(void)
{
    rlPushMatrix();
    rlTranslatef(0,-.241f,0);
    rlScalef(.84f,.84f,1);
    for (int i = 0; i < 2; i++) {
        DrawCardFace(passFace);
        rlRotatef(180,0,1,0);
    }
    // 淡藍透明外殼，側壁、圓角亮邊和透明窗共用卡片輪廓。
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    for (int side = 0; side < 2; side++) {
        rlBegin(RL_QUADS);
        for (int j = 0; j < CARD_POINTS; j++) {
            Vector2 a = CardPoint(j), b = CardPoint(j+1);
            for (int k = 0; k < 4; k++) {
                Vector2 p = k == 0 || k == 3 ? a : b;
                float scale = k < 2 ? 1.09f : 1;
                rlColor4ub(128,209,255,k < 2 ? 200 : 64);
                rlVertex3f(p.x*scale,p.y*scale,.047f);
            }
            rlColor4ub(100,189,237,170);
            rlVertex3f(a.x*1.09f,a.y*1.09f,.047f);
            rlVertex3f(a.x*1.09f,a.y*1.09f,0);
            rlVertex3f(b.x*1.09f,b.y*1.09f,0);
            rlVertex3f(b.x*1.09f,b.y*1.09f,.047f);
        }
        rlEnd();
        rlBegin(RL_TRIANGLES);
        rlColor4ub(152,219,255,30);
        for (int j = 0; j < CARD_POINTS; j++) {
            Vector2 a = CardPoint(j), b = CardPoint(j+1);
            rlVertex3f(0,0,.047f);
            rlVertex3f(a.x,a.y,.047f);
            rlVertex3f(b.x,b.y,.047f);
        }
        rlEnd();
        rlRotatef(180,0,1,0);
    }
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    rlPopMatrix();
}

static void DrawCampusPass(float x, float z)
{
    BeginFloatingItem(x,z,ITEM_CAMPUS_PASS);
    DrawLanyard();
    DrawPassSleeve();
    rlPopMatrix();
    // 翠綠能量沿卡套外緣流動；正面經過下緣，讓卡面標題保持可讀。
    float phase = (float)gameplay.itemTime*PI;
    float y = ITEM_HEIGHT+.1f*sinf(phase);
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    rlBegin(RL_QUADS);
    for (int i = 0; i < 96; i++) {
        for (int k = 0; k < 4; k++) {
            float a = (float)(i+(k == 1 || k == 2))*PI/48;
            float h = y-.32f-.31f*sinf(a)+.13f*cosf(a)+.052f*sinf(phase+2*a);
            float glow = .72f+.28f*sinf(3*a-2*phase);
            rlColor4ub(23,255,155,(unsigned char)(k < 2 ? 245*glow : 0));
            rlVertex3f(x+.87f*cosf(a),h+(k < 2 ? .045f : -.035f),z+.82f*sinf(a));
        }
    }
    rlEnd();
    EndBlendMode();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

// 透明六角晶格：持有時環繞玩家，消耗後向外散開並淡出。
static void PassHexagon(float radius, float alpha)
{
    rlBegin(RL_TRIANGLES);
    for (int j = 0; j < 6; j++) {
        rlColor4ub(25,231,149,(unsigned char)(alpha*60));
        rlVertex3f(0,0,0);
        for (int k = j; k <= j+1; k++) {
            float angle = (float)k*PI/3+PI/6;
            rlColor4ub(0,225,137,(unsigned char)(alpha*20));
            rlVertex3f(radius*cosf(angle),radius*sinf(angle),0);
        }
    }
    rlEnd();
    rlBegin(RL_QUADS);
    rlColor4ub(60,255,175,(unsigned char)(alpha*225));
    for (int j = 0; j < 6; j++) {
        for (int k = 0; k < 4; k++) {
            float angle = (float)(j+(k == 1 || k == 2))*PI/3+PI/6;
            float r = radius*(k < 2 ? 1 : .92f);
            rlVertex3f(r*cosf(angle),r*sinf(angle),0);
        }
    }
    rlEnd();
}

static void DrawPassEffects(void)
{
    bool active = gameplay.remaining[ITEM_CAMPUS_PASS] > 0;
    float flash = (float)gameplay.passFlash;
    if (!active && flash <= 0) return;
    Vector3 center = gameplay.effectCenter;
    float phase = (float)gameplay.itemTime*PI/3;
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    for (int row = -1; row <= 1; row++) {
        for (int i = 0; i < 12; i++) {
            float a = phase + ((float)i+(row == 0 ? 0 : .5f))*PI/6;
            float pulse = .65f+.22f*cosf(3*a+phase);
            rlPushMatrix();
            rlTranslatef(center.x,center.y,center.z);
            rlRotatef(a*RAD2DEG,0,1,0);
            if (active) {
                rlPushMatrix();
                rlTranslatef(0,.40f*(float)row,.86f);
                PassHexagon(.25f,pulse);
                rlPopMatrix();
            }
            if (flash > 0) {
                float spread = 1-flash;
                rlTranslatef(0,(.4f+.56f*spread)*(float)row,.86f+spread*(1.1f+.32f*pulse));
                if (spread > 0) {
                    DrawCylinderEx((Vector3){0,0,-spread*.7f},Vector3Zero(),.004f,.032f,6,
                                   Fade((Color){18,255,165,255},flash));
                }
                rlRotatef(135*spread,0,0,1);
                PassHexagon(.26f*flash,flash);
                DrawGoldStar(Vector3Zero(),.16f*flash);
            }
            rlPopMatrix();
        }
    }
    EndBlendMode();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

// 福袋截面由底部向上，越過波浪形袋口後折回內側。收束處的皺褶最深。
typedef struct { float y, radius, fold; } BagSection;
static const BagSection bagProfile[] = {
    {-.60f,0,0}, {-.60f,.30f,.008f}, {-.585f,.43f,.016f}, {-.55f,.51f,.020f},
    {-.49f,.565f,.028f}, {-.42f,.594f,.020f}, {-.34f,.606f,.012f},
    {-.26f,.60f,.008f}, {-.18f,.584f,.007f}, {-.10f,.557f,.008f},
    {-.02f,.516f,.017f}, {.06f,.461f,.027f}, {.13f,.398f,.039f},
    {.19f,.333f,.052f}, {.245f,.266f,.047f}, {.30f,.201f,.036f},
    {.35f,.167f,.023f}, {.40f,.168f,.019f}, {.45f,.20f,.034f},
    {.51f,.245f,.045f}, {.58f,.291f,.053f}, {.64f,.326f,.059f},
    {.66f,.322f,.059f}, {.658f,.298f,.058f}, {.625f,.276f,.052f},
    {.53f,.211f,.042f}, {.42f,.14f,.018f}, {.38f,0,0}
};
#define BAG_ROWS (sizeof bagProfile/sizeof bagProfile[0])
#define BAG_SIDES 80

static Vector3 BagPoint(int row, float angle)
{
    BagSection s = bagProfile[row];
    float a = angle + .16f*s.y + .09f*sinf(3*angle + 5*s.y);
    float pleat = .72f*cosf(9*a) + .28f*sinf(16*a+.5f);
    float radius = s.radius + s.fold*pleat;
    float hem = Clamp((s.y-.42f)*4,0,1)*(.035f*sinf(6*a)+.021f*cosf(3*a));
    return (Vector3){radius*sinf(angle),s.y+hem,.88f*radius*cosf(angle)};
}

typedef struct { Vector3 p, normal; Color color; } BagVertex;

// 只快取本地座標與法線；轉動時以場景固定的主光和側光更新頂點色。
static void DrawBagCloth(float angle)
{
    static BagVertex mesh[BAG_ROWS][BAG_SIDES];
    static bool ready;
    if (!ready) {
        for (int row = 0; row < (int)BAG_ROWS; row++) {
            for (int i = 0; i < BAG_SIDES; i++) {
                float a = (float)i*2*PI/BAG_SIDES;
                int below = row > 0 ? row-1 : 0;
                int above = row+1 < (int)BAG_ROWS ? row+1 : row;
                Vector3 across = {cosf(a),0,-.88f*sinf(a)};
                if (row > 0 && above != row)
                    across = Vector3Subtract(BagPoint(row,a+.01f),BagPoint(row,a-.01f));
                Vector3 up = Vector3Subtract(BagPoint(above,a),BagPoint(below,a));
                mesh[row][i].p = BagPoint(row,a);
                mesh[row][i].normal = Vector3Normalize(Vector3CrossProduct(across,up));
            }
        }
        ready = true;
    }
    float c = cosf(angle), s = sinf(angle);
    for (int row = 0; row < (int)BAG_ROWS; row++) {
        for (int i = 0; i < BAG_SIDES; i++) {
            BagVertex *v = &mesh[row][i];
            Vector3 n = v->normal;
            float x = c*n.x+s*n.z, z = c*n.z-s*n.x;
            float key = Clamp(-.48f*x+.65f*n.y+.59f*z,0,1);
            float fill = Clamp(.52f*x+.22f*n.y+.42f*z,0,1);
            float shine = powf(Clamp(-.34f*x+.43f*n.y+.837f*z,0,1),22);
            float rim = powf(Clamp(.93f*x+.34f*n.y-.12f*z,0,1),8);
            float light = .18f+.69f*key+.48f*fill;
            if (row >= 24) light *= .53f;
            Color shade = ColorLerp((Color){144,55,7,255},(Color){255,164,9,255},Clamp(light*1.8f,0,1));
            shade = ColorLerp(shade,(Color){255,222,63,255},Clamp((light-.46f)*2,0,1));
            v->color = ColorLerp(shade,(Color){255,250,174,255},Clamp(.79f*shine+.72f*rim,0,1));
        }
    }
    rlBegin(RL_QUADS);
    for (int row = 0; row < (int)BAG_ROWS-1; row++) {
        for (int i = 0; i < BAG_SIDES; i++) {
            for (int k = 0; k < 4; k++) {
                BagVertex v = mesh[row+k/2][(i+(k == 1 || k == 2))%BAG_SIDES];
                rlColor4ub(v.color.r,v.color.g,v.color.b,255);
                rlVertex3f(v.p.x,v.p.y,v.p.z);
            }
        }
    }
    rlEnd();
}

// 帽徽沿著袋身的角度與截面插值，避免圖案直線切入曲面。
static void CapPatch(float bottom, float top, float left, float right, float upperLeft, float upperRight)
{
    int columns = 1+(int)(fmaxf(right-left,upperRight-upperLeft)*14);
    for (int j = 0; j < 8; j++) {
        for (int i = 0; i < columns; i++) {
            for (int k = 0; k < 4; k++) {
                float u = (float)(i+(k == 1 || k == 2))/(float)columns;
                float v = (float)(j+k/2)/8;
                float a = Lerp(Lerp(left,right,u),Lerp(upperLeft,upperRight,u),v);
                float row = Lerp(bottom,top,v);
                int r = (int)row;
                Vector3 p = Vector3Lerp(BagPoint(r,a),BagPoint(r+1,a),row-(float)r);
                float shine = Clamp(.45f-.55f*a+.25f*cosf(8*a),0,1);
                rlColor4ub((unsigned char)(97+76*shine),(unsigned char)(41+47*shine),4,255);
                rlVertex3f(p.x*1.012f,p.y,p.z*1.012f);
            }
        }
    }
}

static void DrawCapEmblem(void)
{
    rlBegin(RL_QUADS);
    CapPatch(8.25f,9.67f,0,0,-.64f,.64f);
    CapPatch(9.67f,11.62f,-.64f,.64f,0,0);
    CapPatch(6.76f,7.95f,-.31f,.31f,-.33f,.33f);
    CapPatch(7.95f,8.66f,-.33f,0,-.33f,-.33f);
    CapPatch(7.95f,8.66f,0,.33f,.33f,.33f);
    CapPatch(6.2f,6.76f,0,0,-.31f,.31f);
    CapPatch(7.57f,9.55f,.48f,.515f,.48f,.515f);
    CapPatch(6.72f,7.66f,.425f,.56f,.48f,.515f);
    rlEnd();
}

// 蝴蝶結兩翼折回中央，兩條垂帶沿袋身展開，末端剪成燕尾。
static void DrawBowRibbon(float side, bool tail)
{
    rlBegin(RL_QUADS);
    for (int i = 0; i < 28; i++) {
        for (int j = 0; j < 8; j++) {
            for (int k = 0; k < 4; k++) {
                float t = (float)(i+(k == 1 || k == 2))/28;
                float w = (float)(j+k/2)/4-1;
                float arc = sinf(PI*t);
                float x,y,z,light;
                if (tail) {
                    x = .065f+.31f*t+.06f*arc+w*.068f;
                    y = .37f-.35f*t+.033f*sinf(2*PI*t)+.055f*(1-fabsf(w))*t*t*t;
                    z = .24f+.16f*t+.036f*arc-.035f*w+.017f*sinf(PI*w);
                    light = .46f+.24f*cosf(PI*w)+.19f*sinf(3*PI*t);
                } else {
                    x = .045f+.38f*arc+.025f*w*arc;
                    y = .37f+.107f*arc+w*(.051f+.083f*arc);
                    z = .242f+.11f*sinf(2*PI*t)+.027f*cosf(PI*w)-.026f*arc;
                    light = .43f+.28f*cosf(PI*w)+.22f*sinf(4*PI*t)+.11f*side;
                }
                Color col = ColorLerp((Color){73,2,29,255},(Color){222,26,66,255},Clamp(light,0,1));
                if (fabsf(w) > .99f) col = (Color){248,87,86,255};
                rlColor4ub(col.r,col.g,col.b,255);
                rlVertex3f(side*x,y,z);
            }
        }
    }
    rlEnd();
}

static void DrawScholarshipBow(void)
{
    DrawCylinder((Vector3){0,.315f,0},.21f,.216f,.104f,40,(Color){121,5,38,255});
    DrawCylinder((Vector3){0,.361f,0},.22f,.22f,.023f,40,(Color){201,23,56,255});
    rlDrawRenderBatchActive();
    rlDisableBackfaceCulling();
    for (int side = -1; side <= 1; side += 2) {
        DrawBowRibbon((float)side,true);
        DrawBowRibbon((float)side,false);
    }
    rlDrawRenderBatchActive();
    rlEnableBackfaceCulling();
    // 結頭中間微微收腰，兩端保留緞帶捲邊及斜向高光。
    rlBegin(RL_QUADS);
    for (int i = 0; i < 24; i++) {
        for (int j = 0; j < 12; j++) {
            for (int k = 0; k < 4; k++) {
                float a = (float)(i+(k == 1 || k == 2))*PI/12;
                float t = (float)(j+k/2)*PI/12;
                float r = .11f*powf(fmaxf(0,sinf(t)),.48f);
                float light = Clamp(.28f+.46f*cosf(a+.65f)-.23f*cosf(t)+.12f*cosf(5*t+a),0,1);
                Color color = ColorLerp((Color){85,1,28,255},(Color){244,43,67,255},light);
                rlColor4ub(color.r,color.g,color.b,255);
                rlVertex3f(r*sinf(a)-.012f*cosf(t),.37f-.113f*cosf(t),.31f+r*cosf(a));
            }
        }
    }
    rlEnd();
}

// 獎學金專用浮雕金幣，只有繪製座標，不加入場上金幣陣列。
static void DrawPrizeCoin(Vector3 p, float size, float spin, float tilt)
{
    rlPushMatrix();
    rlTranslatef(p.x,p.y,p.z);
    rlRotatef(tilt,0,0,1);
    rlRotatef(spin,0,1,0);
    rlScalef(size,size,size);
    for (int side = 0; side < 2; side++) {
        rlRotatef(180,0,1,0);
        const float radii[] = {1,1,.94f,.81f,.76f,0};
        const float depth[] = {0,.12f,.17f,.17f,.127f,.127f};
        const Color palette[] = {{188,87,0,255},{255,155,4,255},{255,244,135,255},
                                 {255,203,21,255},{219,125,1,255},{255,193,9,255}};
        rlBegin(RL_QUADS);
        for (int i = 0; i < 28; i++) {
            for (int b = 0; b < 5; b++) {
                for (int k = 0; k < 4; k++) {
                    int ring = b+k/2;
                    float a = (float)(i+(k == 1 || k == 2))*PI/14;
                    Color c = palette[ring];
                    if (b == 0 && i%2) c = (Color){158,76,9,255};
                    if (b > 0) c = ColorLerp(c,WHITE,.38f*powf(fabsf(cosf(a+spin*DEG2RAD)),8));
                    rlColor4ub(c.r,c.g,c.b,255);
                    rlVertex3f(radii[ring]*cosf(a),radii[ring]*sinf(a),depth[ring]);
                }
            }
        }
        rlEnd();
        rlBegin(RL_TRIANGLES);
        for (int i = 0; i < 10; i++) {
            rlColor4ub(255,254,177,255);
            rlVertex3f(0,0,.24f);
            for (int j = i; j <= i+1; j++) {
                float a = PI/2+(float)j*PI/5;
                float r = j%2 ? .28f : .63f;
                rlColor4ub(255,i%2 ? 182 : 240,43,255);
                rlVertex3f(r*cosf(a),r*sinf(a),.14f);
            }
        }
        rlEnd();
    }
    rlPopMatrix();
}

static void GoldWave(Vector3 center, float radius, float alpha)
{
    rlBegin(RL_QUADS);
    for (int i = 0; i < 72; i++) {
        for (int k = 0; k < 4; k++) {
            float a = (float)(i+(k == 1 || k == 2))*PI/36;
            float r = radius*(k < 2 ? .88f : 1);
            rlColor4ub(255,214,64,k < 2 ? 0 : (unsigned char)(235*alpha));
            rlVertex3f(center.x+r*cosf(a),center.y,center.z+r*sinf(a));
        }
    }
    rlEnd();
}

static void DrawScholarship(float x, float z)
{
    float time = (float)gameplay.itemTime, phase = time*PI;
    float y = ITEM_HEIGHT+.1f*sinf(phase);
    BeginFloatingItem(x,z,ITEM_SCHOLARSHIP);
    DrawBagCloth(phase/3);
    DrawCapEmblem();
    DrawScholarshipBow();
    rlPopMatrix();
    // 正前方的幣降至袋身下緣，保留帽徽輪廓。
    for (int i = 0; i < 5; i++) {
        float a = phase+(float)i*2*PI/5;
        Vector3 p = {x+.87f*cosf(a),y-.45f*sinf(a)+.17f*cosf(2*a),z+.79f*sinf(a)};
        DrawPrizeCoin(p,.144f,time*180+(float)i*53,23*cosf(a));
    }
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    GoldWave((Vector3){x,.04f,z},.42f+.026f*cosf(phase),.85f);
    GoldWave((Vector3){x,.065f,z},.79f+.05f*sinf(phase),.77f);
    for (int i = 0; i < 18; i++) {
        float t = fmodf(time+(float)i*.219f,1);
        float a = phase+(float)i*2.4f;
        Vector3 p = {x+.80f*cosf(a),y-.78f+1.65f*t,z+.65f*sinf(a)};
        DrawGoldStar(p,(i%3 ? .065f : .108f)*sinf(t*PI));
    }
    EndBlendMode();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

static void DrawPrizeLabel(Vector3 p, float t)
{
    rlPushMatrix();
    rlTranslatef(p.x-.82f,p.y+1.05f+.25f*t,p.z+.36f);
    float scale = fminf(1,(1-t)*6)*(1+.12f*sinf(PI*t));
    rlScalef(scale,scale,scale);
    rlRotatef(7,0,0,1);
    for (int layer = 0; layer < 3; layer++) {
        float w = .10f-.022f*(float)layer;
        rlBegin(RL_QUADS);
        if (layer == 0) rlColor4ub(107,50,3,255);
        if (layer == 1) rlColor4ub(255,158,0,255);
        if (layer == 2) rlColor4ub(255,241,77,255);
        InkLine(0,-.41f,0,-.24f,0,w);
        InkLine(0,-.325f,-.085f,-.325f,.085f,w);
        InkLine(0,-.116f,.082f,-.04f,.15f,w);
        InkLine(0,-.04f,.15f,-.04f,-.15f,w);
        InkLine(0,-.11f,-.15f,.023f,-.15f,w);
        for (int i = 0; i < 36; i++) {
            for (int k = 0; k < 4; k++) {
                float a = (float)(i+(k == 1 || k == 2))*PI/18;
                float edge = k < 2 ? w*.5f : -w*.5f;
                rlVertex3f(.224f+(.10f+edge)*cosf(a),(.153f+edge)*sinf(a),.016f);
            }
        }
        rlEnd();
        rlTranslatef(0,.006f,.006f);
    }
    rlPopMatrix();
}

static Vector3 PrizeOffset(float a, float u)
{
    float reach = u < .4f ? 1-powf(1-u/.4f,3) : 1-powf((u-.4f)/.6f,2);
    Vector3 offset = {1.52f*cosf(a),.76f*sinf(a)+.63f-.98f*u,.64f*cosf(2*a)+.46f};
    return Vector3Scale(offset,reach);
}

static void DrawScholarshipEffects(void)
{
    if (gameplay.scholarshipFx <= 0) return;
    float t = 1-(float)(gameplay.scholarshipFx/SCHOLARSHIP_SECONDS);
    Vector3 center = gameplay.effectCenter;
    // 先噴發再收回；每枚金幣略微錯開，終點隨最新玩家盒移動。
    for (int i = 0; i < 10; i++) {
        float a = (float)i*PI/5+.21f;
        float u = Clamp((t-.018f*(float)(i%5))/.90f,0,1);
        if (u <= 0 || u >= 1) continue;
        Vector3 p = Vector3Add(center,PrizeOffset(a,u));
        float r = .153f*Clamp(fminf(u,1-u)*8,0,1);
        for (int j = 1; j <= 6; j++) {
            float before = u-.023f*(float)j;
            if (before <= 0) break;
            Vector3 trail = Vector3Add(center,PrizeOffset(a,before));
            DrawSphereEx(trail,r*.043f*(float)(7-j),4,6,Fade(GOLD,1-(float)j/7));
        }
        DrawPrizeCoin(p,r,540*u+37*(float)i,24*sinf(a+u*PI));
    }
    DrawPrizeLabel(center,t);
    BeginBlendMode(BLEND_ADDITIVE);
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    for (int i = 0; i < 2; i++) {
        float u = Clamp((t-.15f*(float)i)*1.35f,0,1);
        if (u > 0 && u < 1)
            GoldWave((Vector3){center.x,center.y-.34f+.26f*u,center.z},.3f+1.84f*u,1-u);
    }
    for (int i = 0; i < 30; i++) {
        float a = (float)i*2.4f;
        float r = (.9f+.23f*(float)(i%5))*sinf(t*PI);
        Vector3 p = {center.x+r*cosf(a),center.y+r*sinf(a)*.68f+.44f*t,center.z+.46f*cosf(3*a)};
        DrawGoldStar(p,.105f*sinf(t*PI)*fabsf(sinf(12*t+a)));
    }
    EndBlendMode();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}

Model GameplayCard(void) { return studentCard; }

void GameplayFallback(GPItem item)
{
    float x=item.position.x,z=item.position.z;
    rlPushMatrix();
    rlTranslatef(0, item.position.y - ITEM_HEIGHT, 0);
    switch(item.type){
        case ITEM_STUDENT_ID: DrawStudentId(x,z); break;
        case ITEM_CREDIT_MAGNET: DrawCreditMagnet(x,z); break;
        case ITEM_ENERGY_DRINK: DrawEnergyDrink(x,z); break;
        case ITEM_PERFECT_EXAM: DrawPerfectExam(x,z); break;
        case ITEM_CAMPUS_PASS: DrawCampusPass(x,z); break;
        case ITEM_SCHOLARSHIP: DrawScholarship(x,z); break;
        default: break;
    }
    rlPopMatrix();
}

void GameplayLabels(Vector3 center,bool exam,float prize)
{
    if(exam) DrawExamLabel(center,0);
    if(prize>0) DrawPrizeLabel(center,1-prize);
}

void GameplaySnapshot(const Game *game,GPFrame *out)
{
    *out=(GPFrame){.pickupAge=-1,.hitAge=-1};
    if(!game || game->state==GAME_MENU) return;
    out->center=gameplay.effectCenter;
    out->time=(float)gameplay.itemTime;
    out->coinSpin=(float)(gameplay.coinSpinTime/COIN_SPIN_PERIOD)*360;
    out->flash=(float)gameplay.passFlash;
    out->prize=(float)(gameplay.scholarshipFx/SCHOLARSHIP_SECONDS);
    for(int i=0;i<ITEM_TYPE_COUNT;i++) out->active[i]=gameplay.remaining[i]>0;
    for(int i=0;i<gameplay.itemCount;i++){
        GameplayItem item=gameplay.items[i];
        out->items[out->count++]=(GPItem){item.type,{LaneX(item.lane),ITEM_HEIGHT,game->distance-item.distance}};
    }
    for(int i=0;i<MAX_COINS;i++){
        Coin c=gameplay.coins[i];
        if(c.active) out->coins[out->coinCount++]=(Vector3){LaneX(c.lane),COIN_HEIGHT,game->distance-c.distance};
    }
    for(int i=0;i<gameplay.flightCount;i++){
        CoinFlight f=gameplay.flights[i];
        float t=(float)(f.age/COIN_FLIGHT_SECONDS);
        out->trail[out->flightCount]=FlightPoint(f.origin,fmaxf(0,t-.29f));
        out->flights[out->flightCount++]=FlightPoint(f.origin,t);
    }
}

void DrawGameplay(const Game *game)
{
    if (!game || game->state == GAME_MENU || !ValidDistance(game->distance)) return;
    GPFrame frame;
    GameplaySnapshot(game, &frame);
    GameplayDrawLegacy(&frame);
}

void GameplayDrawLegacy(const GPFrame *frame)
{
    // 圓柱軸從 +Z 朝 +X 旋轉，兩端各距中心半個厚度。
    float angle = (float)(gameplay.coinSpinTime / COIN_SPIN_PERIOD) * 2.0f * PI;
    float dx = sinf(angle) * COIN_THICKNESS * 0.5f;
    float dz = cosf(angle) * COIN_THICKNESS * 0.5f;
    for (int i = 0; i < frame->coinCount; i++) {
        Vector3 center = frame->coins[i];
        Vector3 back = {center.x - dx, center.y, center.z - dz};
        Vector3 front = {center.x + dx, center.y, center.z + dz};
        DrawCylinderEx(back, front, COIN_RADIUS, COIN_RADIUS, 32, GOLD);
    }
    for (int i = 0; i < frame->count; i++) {
        GPItem item = frame->items[i];
        if (item.type == ITEM_STUDENT_ID && !studentCard.meshCount && (!cardFront.id || !cardBack.id)) continue;
        if (item.type == ITEM_CAMPUS_PASS && (!passFace.id || !passStrap.id)) continue;
        GameplayFallback(item);
    }
    rlPushMatrix();
    rlTranslatef(0, frame->groundY, 0);
    DrawMagnetEffects();
    DrawSpeedEffects();
    DrawExamEffects();
    DrawPassEffects();
    DrawScholarshipEffects();
    rlPopMatrix();
}

// 使用獨立的亂數序列，重開時可重現相同排列。
static unsigned int NextRandom(unsigned int *seed)
{
    *seed = *seed * 1664525u + 1013904223u;
    return *seed >> 16;
}

static bool CoinPathClear(int lane, float first, float last,
                          const BoundingBox *obstacles, int count)
{
    // 以站立角色（寬 0.8、高 1.8）保留整串通道，包含金幣間的空隙。
    float x = LaneX(lane);
    float width = 0.4f + COIN_MARGIN;
    float depth = COIN_HALF_SIZE + COIN_MARGIN;
    BoundingBox path = {
        {x - width, 0.0f, first - depth},
        {x + width, 1.8f, last + depth}
    };
    for (int i = 0; i < count; i++) {
        // 兩個盒子都使用里程，不再轉換 Z。
        if (GameplayOverlaps(path, obstacles[i])) return false;
    }
    return true;
}

static int ChooseCoinLane(float first, float last, const BoundingBox *obstacles,
                          int count, unsigned int *seed)
{
    int lanes[LANE_COUNT];
    int available = 0;
    for (int lane = 0; lane < LANE_COUNT; lane++) {
        if (first == COIN_START && lane != 1) continue;
        int change = lane - gameplay.lastCoinLane;
        if (change < -1 || change > 1) continue;
        if (CoinPathClear(lane, first, last, obstacles, count)) {
            lanes[available++] = lane;
        }
    }
    if (available == 0) return -1;
    return lanes[NextRandom(seed) % (unsigned int)available];
}

static void GenerateCoinsAhead(float distance, const BoundingBox *obstacles,
                               int count, float knownThrough)
{
    float limit = fminf(distance + COIN_LOOKAHEAD, knownThrough);
    if (limit <= distance) return;

    // 距離突增或資料延遲時，不補生已錯過或緊貼玩家的金幣。
    if (gameplay.nextCoinDistance < distance + COIN_HALF_SIZE + COIN_MARGIN) {
        gameplay.nextCoinDistance = distance + COIN_START;
    }
    while (gameplay.nextCoinDistance < limit) {
        // 整串能放下才提交亂數狀態，等待更多資料或空位不會改變排列。
        unsigned int seed = gameplay.coinSeed;
        int length = 3 + (int)(NextRandom(&seed) % 3);
        float first = gameplay.nextCoinDistance;
        float last = first + (float)(length - 1) * COIN_SPACING;
        if (last + COIN_HALF_SIZE + COIN_MARGIN > limit) break;

        int slots[5];
        int found = 0;
        for (int i = 0; i < MAX_COINS && found < length; i++) {
            if (!gameplay.coins[i].active) slots[found++] = i;
        }
        if (found < length) break;

        int lane = ChooseCoinLane(first, last, obstacles, count, &seed);
        if (lane >= 0) {
            for (int i = 0; i < length; i++) {
                gameplay.coins[slots[i]] = (Coin){true, lane, first + (float)i * COIN_SPACING};
            }
            gameplay.lastCoinLane = lane;
        }
        // 全部跑道受阻也跳過這組，避免一直嘗試同一里程。
        float next = last + 9 + (float)(NextRandom(&seed) % 7);
        if (next <= first) break;
        gameplay.nextCoinDistance = next;
        gameplay.coinSeed = seed;
    }
}

// 只處理步驟開始時已存在的金幣。即使本幀會死亡，也用原終點算時間，
// 不可用縮短後的死亡里程搭配完整幀的玩家盒。
static int ProcessCoinEvents(const GameplayMotion *motion, const double *deathTime)
{
    int collected = 0;
    for (int i = 0; i < MAX_COINS; i++) {
        Coin *coin = &gameplay.coins[i];
        if (!coin->active) continue;
        double time;
        if (MotionHit(motion, CoinBounds(coin), &time) && (!deathTime || time < *deathTime)) {
            coin->active = false;
            collected++;
            if (gameplay.stats.coins < INT_MAX) gameplay.stats.coins++;
        } else if (!deathTime && coin->distance <= motion->currentDistance - COIN_RECYCLE) {
            coin->active = false;
        }
    }
    return collected;
}

void GameplayUpdateCoins(const Game *game, BoundingBox playerBox,
                         const BoundingBox *obstacles, int obstacleCount, float knownThrough)
{
    CoinMotion *previous = &gameplay.previousCoinMotion;
    if (!game || game->state != GAME_RUNNING || gameplay.finished ||
        !ValidDistance(game->distance) || !ValidBox(playerBox) ||
        !ValidDistance(knownThrough) || !ValidObstacles(obstacles, obstacleCount)) {
        previous->valid = false;
        return;
    }
    InitGameplay();
    // 舊入口自行推測連續性，保留 12 公尺保護。倒退由 ContinuousMotion 排除。
    GameplayMotion motion = {
        .hasPrevious = previous->valid && game->distance - previous->distance <= COIN_MAX_SWEEP_DISTANCE,
        .previousPlayerBox = previous->playerBox,
        .previousDistance = previous->distance,
        .currentPlayerBox = playerBox,
        .currentDistance = game->distance
    };
    ProcessCoinEvents(&motion, NULL);
    GenerateCoinsAhead(game->distance, obstacles, obstacleCount, knownThrough);
    gameplay.stats.score = CalculateScore(game->distance, gameplay.stats.coins);
    *previous = (CoinMotion){true, game->distance, playerBox};
}

GameplayFrameResult GameplayProcessFrame(Game *game, float dt, const GameplayMotion *motion,
                                         const BoundingBox *obstacles, int obstacleCount,
                                         float knownThrough)
{
    GameplayFrameResult result = {.obstacle.obstacleIndex = -1};
    if (!game || game->state != GAME_RUNNING || gameplay.finished || !motion ||
        !isfinite(dt) || dt < 0.0f || !ValidDistance(game->speed) ||
        game->distance != motion->currentDistance || !ValidDistance(knownThrough)) return result;

    double deathTime = 0.0;
    GameplayObstacleHit first = FindFirstObstacleHit(motion, obstacles, obstacleCount, &deathTime);
    if (!first.valid) return result;

    // 玩家最前端里程為 distance - min.z。線性移動只需檢查兩端的最大值。
    double through = (double)motion->currentDistance - motion->currentPlayerBox.min.z;
    if (ContinuousMotion(motion)) {
        through = fmax(through, (double)motion->previousDistance - motion->previousPlayerBox.min.z);
    }
    if (knownThrough < game->distance || knownThrough < through) return result;

    // 全部驗證完成才提交事件。新入口不讀取或延續舊入口的跨幀歷史。
    InitGameplay();
    gameplay.runDistance = motion->currentDistance; // 金幣/道具盒地面偏移的參考里程（舊入口無分段推進）
    gameplay.previousCoinMotion.valid = false;
    result.processed = true;
    result.obstacle = first;
    {
        // 碰撞分類（《地鐵跑酷》式）：狠撞才結算死亡；輕擦/受保護抵擋改走危機，不直接判死。
        bool fatal = false;
        bool stumble = false;
        if (first.hit) {
            const BoundingBox *hitBox = (first.obstacleIndex >= 0 && first.obstacleIndex < obstacleCount)
                ? &obstacles[first.obstacleIndex] : NULL;
            BoundingBox curMileage = {{motion->currentPlayerBox.min.x, motion->currentPlayerBox.min.y,
                                       motion->currentDistance - motion->currentPlayerBox.max.z},
                                      {motion->currentPlayerBox.max.x, motion->currentPlayerBox.max.y,
                                       motion->currentDistance - motion->currentPlayerBox.min.z}};
            BoundingBox prevMileage = {{motion->previousPlayerBox.min.x, motion->previousPlayerBox.min.y,
                                        motion->previousDistance - motion->previousPlayerBox.max.z},
                                       {motion->previousPlayerBox.max.x, motion->previousPlayerBox.max.y,
                                        motion->previousDistance - motion->previousPlayerBox.min.z}};
            PlayerHitClass cls = hitBox
                ? PlayerClassifyObstacleHit(&game->player, &curMileage, &prevMileage, hitBox)
                : PLAYER_HIT_FATAL;
            bool prot = IsPlayerInvincible(&game->player) || GetPlayerPassCharges(&game->player) > 0;
            if (prot) {
                stumble = true; // 學生證免疫/通行證抵擋：不死（main 呼叫 PlayerTriggerStumbleDanger 處理抵擋反應）
            } else if (cls == PLAYER_HIT_LIGHT && PlayerIsInScrapeGrace(&game->player)) {
                stumble = false; // 同障礙物脫離寬限內：不重複觸發也不判死
                fatal = false;
            } else if (cls == PLAYER_HIT_LIGHT && !IsPlayerInDanger(&game->player) &&
                       !PlayerIsChaserOnScreen(&game->player)) {
                stumble = true; // 追逐者不在畫面中的首次輕擦：進入危機（main 呼叫 PlayerTriggerStumbleDanger）；
                                // 追逐者已在畫面中時輕擦直接走下方致命路徑（一次被抓，不必兩次）
            } else {
                fatal = true; // 狠撞或危機中再次碰撞：結算死亡（main 呼叫 TriggerPlayerHit 呈現撲抓/跌倒）
            }
        }
        result.stumbleTriggered = stumble;
        result.coinsCollected = ProcessCoinEvents(motion, fatal ? &deathTime : NULL);
        if (fatal) {
            game->distance = first.hitDistance;
            UpdateGameplay(game, (float)(dt * deathTime));
            GameplayGameOver(game);
            result.gameOverTriggered = true;
        } else {
            GenerateCoinsAhead(game->distance, obstacles, obstacleCount, knownThrough);
            UpdateGameplay(game, dt);
        }
    }
    return result;
}

// 道具使用獨立洗牌袋，只有確定能放置時才消耗種類。
static GameplayItemType DrawItemType(void)
{
    if (gameplay.bagLeft == 0) {
        for (int i = 0; i < ITEM_TYPE_COUNT; i++) gameplay.bag[i] = (GameplayItemType)i;
        for (int i = ITEM_TYPE_COUNT - 1; i > 0; i--) {
            int j = (int)(NextRandom(&gameplay.itemSeed) % (unsigned int)(i + 1));
            GameplayItemType temp = gameplay.bag[i];
            gameplay.bag[i] = gameplay.bag[j];
            gameplay.bag[j] = temp;
        }
        gameplay.bagLeft = ITEM_TYPE_COUNT;
    }
    return gameplay.bag[--gameplay.bagLeft];
}

static BoundingBox ItemBounds(GameplayItem item)
{
    float x = LaneX(item.lane);
    float cy = ITEM_HEIGHT + GroundYForMileage(x, item.distance);
    return (BoundingBox){{x - 0.55f, cy - 0.55f, item.distance - 0.45f},
                         {x + 0.55f, cy + 0.55f, item.distance + 0.45f}};
}

// 保守驗證站立路徑：每段可原道或換相鄰道。以 12 m/s 橫移、
// 20.8 m/s 前進計算，換一條道需 5.2 m，預留至 6 m。
static bool ClearRoute(float x0, float x1, float from, float to,
                       const BoundingBox *boxes, int count)
{
    if (fabsf(x1 - x0) * RUN_MAX_SPEED > (to - from) * 12.0) return false;
    // 密集障礙間換道時，只檢查角色真正掃過的斜線，不把兩道整段都視為佔用。
    BoundingBox a = {{x0 - .5f, 0, -.4f}, {x0 + .5f, 1.9f, .4f}};
    BoundingBox b = {{x1 - .5f, 0, -.4f}, {x1 + .5f, 1.9f, .4f}};
    for (int i = 0; i < count; i++) {
        if (boxes[i].max.z < from - .4f || boxes[i].min.z > to + .4f) continue;
        if (GameplaySweepHit(a, from, b, to, boxes[i], NULL)) return false;
    }
    return true;
}

// 位元集合記錄可到達的跑道；保留道具前後各 3 m 直道及後續 18 m 出口。
static int ReachableLanes(float from, float to, int lanes, float startX,
                          const BoundingBox *boxes, int count)
{
    if (to < from) return 0;
    int steps = (int)((to - from) / 6.0f);
    // 短段也要從真實 X 檢查剩餘換道距離與障礙物，不能直接回傳起點遮罩。
    if (steps == 0) steps = 1;
    float z = from;
    for (int step = 0; step < steps; step++) {
        float next = to - (float)(steps - step - 1) * 6.0f;
        int reachable = 0;
        for (int a = 0; a < LANE_COUNT; a++) {
            if (!(lanes & (1 << a))) continue;
            float x = step == 0 ? startX : LaneX(a);
            for (int b = 0; b < LANE_COUNT; b++) {
                if (ClearRoute(x, LaneX(b), z, next, boxes, count)) reachable |= 1 << b;
            }
        }
        if (!reachable) return 0;
        lanes = reachable;
        z = next;
    }
    return lanes;
}

static int ChooseItemLane(float distance, float playerX, float z,
                          const BoundingBox *boxes, int count)
{
    int reachable = ReachableLanes(distance, z - 3, 1, playerX, boxes, count);
    int lanes[LANE_COUNT], available = 0;
    for (int lane = 0; lane < LANE_COUNT; lane++) {
        if (!(reachable & (1 << lane))) continue;
        float x = LaneX(lane);
        if (!CoinPathClear(lane, z - 3, z + 3, boxes, count)) continue;
        if (!ReachableLanes(z + 3, z + 21, 1 << lane, x, boxes, count)) continue;
        bool clear = true;
        for (int i = 0; i < MAX_COINS; i++) {
            const Coin *coin = &gameplay.coins[i];
            if (coin->active && coin->lane == lane && fabsf(coin->distance - z) < 1.5f) {
                clear = false;
                break;
            }
        }
        if (clear) lanes[available++] = lane;
    }
    return available ? lanes[NextRandom(&gameplay.itemSeed) % (unsigned int)available] : -1;
}

static void GenerateItems(float distance, BoundingBox player, const BoundingBox *boxes,
                          int count, float knownThrough)
{
    float limit = fminf(distance + ITEM_LOOKAHEAD, knownThrough - 22.0f);
    float playerX = player.min.x * 0.5f + player.max.x * 0.5f;
    if (gameplay.nextItemDistance < distance + 15) gameplay.nextItemDistance = distance + 15;
    while (gameplay.itemCount < GAMEPLAY_MAX_ITEMS && gameplay.nextItemDistance <= limit) {
        float z = gameplay.nextItemDistance;
        // 讓金幣先確定此路段的排列，未來的金幣串才不會與道具重疊。
        if (gameplay.nextCoinDistance < z + 1.5f) break;
        int lane = ChooseItemLane(distance, playerX, z, boxes, count);
        if (lane < 0) {
            // 前方若必須跳躍或滑行，等玩家通過後再檢查，避免一次跳過整段預生成範圍。
            if (z > distance + 24) break;
            gameplay.nextItemDistance += 3;
        } else {
            GameplayItem item = {gameplay.nextItemId++, DrawItemType(), lane, z};
            gameplay.items[gameplay.itemCount++] = item;
            gameplay.nextItemDistance += 45 + (float)(NextRandom(&gameplay.itemSeed) % 26);
        }
        if (gameplay.nextItemDistance <= z) break;
    }
}

// 玩家橫移、跳躍及尺寸沿整步插值；前進距離則依各段實際速度決定。
static MileageBox PlayerAt(const GameplayStep *step, double elapsed, double distance)
{
    MileageBox a = AtDistance(step->previousPlayerBox, 0);
    MileageBox b = AtDistance(step->currentPlayerBox, 0);
    if (step->dt > 0 && elapsed < step->dt) {
        double t = elapsed / step->dt;
        for (int i = 0; i < 3; i++) {
            b.min[i] = a.min[i] + (b.min[i] - a.min[i]) * t;
            b.max[i] = a.max[i] + (b.max[i] - a.max[i]) * t;
        }
    }
    b.min[2] += distance;
    b.max[2] += distance;
    return b;
}

// 玩家中心相對金幣做線段與球的首次相交，避免高速穿越磁力範圍。
static double MagnetTime(MileageBox a, MileageBox b, const Coin *coin)
{
    double center[] = {LaneX(coin->lane), COIN_HEIGHT + GroundYForMileage(LaneX(coin->lane), coin->distance), coin->distance};
    double vv = 0, pv = 0, outside = -MAGNET_RADIUS * MAGNET_RADIUS;
    double endOutside = outside, endSlope = 0;
    for (int i = 0; i < 3; i++) {
        double start = (a.min[i] + a.max[i]) * 0.5;
        double end = (b.min[i] + b.max[i]) * 0.5;
        double p = start - center[i];
        double v = end - start;
        vv += v * v;
        pv += p * v;
        outside += p * p;
        endOutside += (end - center[i]) * (end - center[i]);
        endSlope += (end - center[i]) * v;
    }
    if (outside <= 0) return 0;
    // 終點仍在靠近或恰好相切時，直接判斷球面，避免求根把到期瞬間算成略早。
    if (endSlope <= 0 && endOutside >= 0) return endOutside == 0 ? 1 : INFINITY;
    double disc = pv * pv - vv * outside;
    if (pv >= 0 || disc < 0) return INFINITY;
    double t = outside / (-pv + sqrt(disc));
    return t <= 1 ? t : INFINITY;
}

static void AddBonus(double points)
{
    if (points >= INT_MAX - gameplay.bonusScore) gameplay.bonusScore = INT_MAX;
    else gameplay.bonusScore += (int)points;
}

static void AwardCoins(GameplayRunResult *result, int amount)
{
    if (amount > INT_MAX - gameplay.stats.coins) amount = INT_MAX - gameplay.stats.coins;
    gameplay.stats.coins += amount;
    result->coinsCollected += amount;
    if (gameplay.remaining[ITEM_PERFECT_EXAM] > 0) AddBonus(amount * POINTS_PER_COIN);
}

static bool AlreadyBlocked(int id)
{
    for (int i = 0; i < gameplay.contactCount; i++) {
        if (gameplay.contacts[i] == id) return true;
    }
    return false;
}

typedef struct {
    double item[GAMEPLAY_MAX_ITEMS];
    double obstacle[GAMEPLAY_MAX_OBSTACLES];
    double coin[MAX_COINS];
} EventTimes;

// 每次只取最近的一批事件。時間皆為本段比例，沒有事件時取終點。
static double NextEvents(MileageBox a, MileageBox b, const GameplayObstacle *obstacles,
                         int count, const bool *blocked, double seconds, EventTimes *events)
{
    double first = 1;
    for (int i = 0; i < gameplay.itemCount; i++) {
        events->item[i] = INFINITY;
        GameplayItem item = gameplay.items[i];
        if (item.id && BoxContact(a, b, ItemBounds(item), &events->item[i]))
            first = fmin(first, events->item[i]);
    }
    for (int i = 0; i < count; i++) {
        events->obstacle[i] = INFINITY;
        if (!blocked[i] && BoxContact(a, b, obstacles[i].bounds, &events->obstacle[i]))
            first = fmin(first, events->obstacle[i]);
    }
    double magnet = gameplay.remaining[ITEM_CREDIT_MAGNET];
    for (int i = 0; i < MAX_COINS; i++) {
        events->coin[i] = INFINITY;
        if (!gameplay.coins[i].active) continue;
        BoxContact(a, b, CoinBounds(&gameplay.coins[i]), &events->coin[i]);
        if (magnet > 0) {
            double t = MagnetTime(a, b, &gameplay.coins[i]);
            // 磁力在到期瞬間已失效，直接接觸仍可收集。
            if (t < 1 || magnet - seconds > TIMER_RESIDUE)
                events->coin[i] = fmin(events->coin[i], t);
        }
        first = fmin(first, events->coin[i]);
    }
    return first;
}

// 只推進已存在的動畫；本段終點新吸到的金幣從下一段才開始飛行。
static void AdvanceCoinFlights(double seconds)
{
    int kept = 0;
    for (int i = 0; i < gameplay.flightCount; i++) {
        CoinFlight flight = gameplay.flights[i];
        flight.age += seconds;
        if (flight.age < COIN_FLIGHT_SECONDS) gameplay.flights[kept++] = flight;
    }
    gameplay.flightCount = kept;
}

static void ConsumeCampusPass(GameplayRunResult *result)
{
    // 本地測試用的通行證由 Player 自行繪製碎裂，正式拾取則由玩法繪製。
    if (gameplay.remaining[ITEM_CAMPUS_PASS] > 0) gameplay.passFlash = 1;
    gameplay.remaining[ITEM_CAMPUS_PASS] = 0;
    result->passConsumed = true;
}

static void ResolveEvents(Game *game, const EventTimes *events, double t, MileageBox player,
                          const GameplayObstacle *obstacles, int count, bool *blocked,
                          const BoundingBox *previousWorldBox, GameplayRunResult *result)
{
    // 同時取得的持續效果先啟用，重複取得只刷新倒數。
    for (int i = 0; i < gameplay.itemCount; i++) {
        GameplayItem *item = &gameplay.items[i];
        if (events->item[i] != t || item->type == ITEM_SCHOLARSHIP) continue;
        gameplay.remaining[item->type] = itemDuration[item->type];
        result->pickups[result->itemsCollected++] = item->type;
        item->id = 0;
    }
    for (int i = 0; i < count; i++) {
        if (events->obstacle[i] != t) continue;
        if (gameplay.remaining[ITEM_STUDENT_ID] > 0) {
            result->shieldBlocks++;
        } else if (gameplay.remaining[ITEM_CAMPUS_PASS] > 0) {
            ConsumeCampusPass(result);
        } else if (!IsPlayerInDanger(&game->player) && !PlayerIsChaserOnScreen(&game->player) &&
                   !PlayerIsInScrapeGrace(&game->player) &&
                   PlayerClassifyObstacleHit(&game->player,
                       &(BoundingBox){{(float)player.min[0], (float)player.min[1], (float)player.min[2]},
                                      {(float)player.max[0], (float)player.max[1], (float)player.max[2]}},
                       previousWorldBox, &obstacles[i].bounds) == PLAYER_HIT_LIGHT) {
            // 輕擦且追逐者不在畫面中：不直接死亡，改走危機（blocked 本段不再重複判定，跨幀由寬限處理）。
            result->stumbleTriggered = true;
        } else {
            result->fatalHit = true;
            result->fatalObstacleId = obstacles[i].id;
            return;
        }
        blocked[i] = true;
    }
    for (int i = 0; i < gameplay.itemCount; i++) {
        GameplayItem *item = &gameplay.items[i];
        if (events->item[i] != t || item->type != ITEM_SCHOLARSHIP) continue;
        AwardCoins(result, 10);
        gameplay.scholarshipFx = SCHOLARSHIP_SECONDS;
        result->pickups[result->itemsCollected++] = item->type;
        item->id = 0;
    }
    for (int i = 0; i < MAX_COINS; i++) {
        Coin *coin = &gameplay.coins[i];
        if (!coin->active) continue;
        if (events->coin[i] == t || (gameplay.remaining[ITEM_CREDIT_MAGNET] > 0 &&
                                     MagnetTime(player, player, coin) == 0)) {
            coin->active = false;
            AwardCoins(result, 1);
            double contact;
            if (gameplay.remaining[ITEM_CREDIT_MAGNET] > 0 && gameplay.flightCount < MAX_COINS &&
                !BoxContact(player, player, CoinBounds(coin), &contact)) {
                Vector3 start = {LaneX(coin->lane), COIN_HEIGHT, (float)(gameplay.runDistance - coin->distance)};
                gameplay.flights[gameplay.flightCount++] = (CoinFlight){start, 0};
            }
        }
    }
}

// 分段至效果到期、難度門檻或下一批接觸。每次零時間事件也必定消耗物件或抵擋碰撞。
static void AdvanceRun(Game *game, const GameplayStep *step, const GameplayObstacle *obstacles, int count,
                       bool *blocked, GameplayRunResult *result)
{
    double left = step->dt;
    do {
        double start = gameplay.runDistance;
        int level = DifficultyAt(start);
        double speed = RunSpeed(level);
        double seconds = left;
        for (int i = 0; i < ITEM_TYPE_COUNT; i++) {
            if (gameplay.remaining[i] > 0) seconds = fmin(seconds, gameplay.remaining[i]);
        }
        double end = start + seconds * speed;
        // 例如 60 FPS 行進五秒可能累加為 39.9999999999999 公尺。
        if (end > start && fabs(end - round(end)) < 1e-10 && round(end) > start) end = round(end);
        double threshold = level * (double)LEVEL_DISTANCE;
        if (level < DifficultyAt(end)) {
            end = threshold;
            seconds = fmin(seconds, (end - start) / speed);
        }

        MileageBox a = PlayerAt(step, result->elapsed, start);
        MileageBox b = PlayerAt(step, result->elapsed + seconds, end);
        EventTimes events;
        double t = NextEvents(a, b, obstacles, count, blocked, seconds, &events);
        double used = seconds * t;
        double distance = t == 1 ? end : start + (end - start) * t;
        // (start, distance) 內的整公尺按原效果計算；終點整公尺在到期與拾取後判斷。
        bool meter = distance > start && distance == floor(distance);
        if (gameplay.remaining[ITEM_PERFECT_EXAM] > 0) {
            double meters = floor(distance) - floor(start) - (meter ? 1 : 0);
            AddBonus(meters * POINTS_PER_METER);
        }
        for (int i = 0; i < ITEM_TYPE_COUNT; i++) {
            // 零時間事件不扣秒；段內事件仍須保留到期前極短的有效區間。
            double remaining = gameplay.remaining[i] - used;
            if (used > 0 && t == 1 && remaining <= TIMER_RESIDUE) remaining = 0;
            gameplay.remaining[i] = fmax(0, remaining);
        }
        gameplay.runDistance = distance;
        left = fmax(0, left - used);
        result->elapsed = step->dt - left;
        MileageBox player = PlayerAt(step, result->elapsed, distance);
        // 等速段內的重疊區間連續。跨段速度改變前，先解除已分離的舊接觸。
        for (int i = 0; i < count; i++) {
            double ignored;
            if (used > 0 && blocked[i] && !BoxContact(player, player, obstacles[i].bounds, &ignored))
                blocked[i] = false;
        }
        AdvanceCoinFlights(used);
        gameplay.passFlash = fmax(0,gameplay.passFlash-used/.48);
        gameplay.scholarshipFx = fmax(0,gameplay.scholarshipFx-used);
        if (gameplay.scholarshipFx < TIMER_RESIDUE) gameplay.scholarshipFx = 0;
        {
            BoundingBox previousWorldBox = {{(float)a.min[0], (float)a.min[1], (float)a.min[2]},
                                            {(float)a.max[0], (float)a.max[1], (float)a.max[2]}};
            ResolveEvents(game, &events, t, player, obstacles, count, blocked, &previousWorldBox, result);
        }
        if (meter && gameplay.remaining[ITEM_PERFECT_EXAM] > 0) AddBonus(POINTS_PER_METER);
    } while (left > 0 && !result->fatalHit);
}

static void RecycleObjects(double distance)
{
    int kept = 0;
    for (int i = 0; i < gameplay.itemCount; i++) {
        GameplayItem item = gameplay.items[i];
        if (item.id && item.distance > distance - ITEM_RECYCLE) gameplay.items[kept++] = item;
    }
    gameplay.itemCount = kept;
    for (int i = 0; i < MAX_COINS; i++) {
        if (gameplay.coins[i].distance <= distance - COIN_RECYCLE) gameplay.coins[i].active = false;
    }
}

GameplayRunResult GameplayProcessRun(Game *game, const GameplayStep *step,
                                     const GameplayObstacle *obstacles, int count,
                                     float knownThrough)
{
    GameplayRunResult result = {0};
    if (!game || game->state != GAME_RUNNING || gameplay.finished || !step ||
        !ValidDistance(game->distance) || !ValidDistance(game->speed) || !ValidDistance(knownThrough) ||
        !isfinite(step->dt) || step->dt < 0 || step->dt > 1 ||
        !ValidBox(step->previousPlayerBox) || !ValidBox(step->currentPlayerBox) ||
        count < 0 || count > GAMEPLAY_MAX_OBSTACLES || (count && !obstacles)) return result;

    double start = CurrentDistance(game);
    double reach = start + RUN_MAX_SPEED * step->dt;
    MileageBox initial = PlayerAt(step, 0, start);
    if (knownThrough < reach || knownThrough < reach - step->currentPlayerBox.min.z ||
        knownThrough < initial.max[2]) return result;
    BoundingBox boxes[GAMEPLAY_MAX_OBSTACLES];
    bool blocked[GAMEPLAY_MAX_OBSTACLES] = {false};
    double time;
    for (int i = 0; i < count; i++) {
        if (obstacles[i].id <= 0 || !ValidBox(obstacles[i].bounds)) return result;
        for (int j = 0; j < i; j++) {
            if (obstacles[i].id == obstacles[j].id) return result;
        }
        boxes[i] = obstacles[i].bounds;
        blocked[i] = AlreadyBlocked(obstacles[i].id) && BoxContact(initial, initial, boxes[i], &time);
    }

    InitGameplay();
    gameplay.previousCoinMotion.valid = false;
    gameplay.runDistance = start;
    result.processed = true;
    // 坡壁由 Player 在幀初的地面查詢判定，不在 Campus 障礙盒清單內。
    if (TakePlayerRampPassHit()) ConsumeCampusPass(&result);
    AdvanceRun(game, step, obstacles, count, blocked, &result);
    game->distance = (float)gameplay.runDistance;
    gameplay.coinSpinTime = fmod(gameplay.coinSpinTime + result.elapsed, COIN_SPIN_PERIOD);
    gameplay.itemTime = fmod(gameplay.itemTime + result.elapsed, 6.0);
    RecycleObjects(gameplay.runDistance);
    if (result.fatalHit) {
        FinishRun(game, gameplay.runDistance);
    } else {
        // 跨步只保留終點仍接觸的 ID。
        MileageBox final = AtDistance(step->currentPlayerBox, gameplay.runDistance);
        gameplay.effectCenter = Vector3Lerp(step->currentPlayerBox.min, step->currentPlayerBox.max, 0.5f);
        gameplay.contactCount = 0;
        for (int i = 0; i < count; i++) {
            if (blocked[i] && BoxContact(final, final, boxes[i], &time))
                gameplay.contacts[gameplay.contactCount++] = obstacles[i].id;
        }
        gameplay.stats.score = CalculateScore(gameplay.runDistance, gameplay.stats.coins);
        GenerateCoinsAhead(game->distance, boxes, count, knownThrough);
        GenerateItems(game->distance, step->currentPlayerBox, boxes, count, knownThrough);
        gameplay.difficulty = DifficultyAt(gameplay.runDistance);
        game->speed = (float)RunSpeed(gameplay.difficulty);
    }
    return result;
}
