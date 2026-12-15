#include "player.h"

#include <stddef.h> // NULL
#include <math.h>   // sinf、cosf（奔跑擺動與四肢角度計算）

// 站立與滑行時的碰撞盒高度（公尺）。滑行時變矮，才能躲過高位障礙物。
#define PLAYER_STANDING_HEIGHT 1.8f
#define PLAYER_SLIDING_HEIGHT  (PLAYER_STANDING_HEIGHT * 0.5f)

// 碰撞盒前後深度（公尺）：軀幹深度約 0.34，左右兩側各留約 0.05，
// 只包住身體核心，不包含背後書包與擺動中的腳跟，避免提前勾到箱子。
#define PLAYER_COLLISION_DEPTH 0.44f

// 換道平滑移動速度（公尺／秒）：每幀朝目標跑道靠近，但不會衝過目標。
#define LANE_SWITCH_SPEED 12.0f

// 跳躍初速與重力加速度（公尺／秒、公尺／秒平方）。
// 紙箱碰撞盒頂部約 1.2 公尺、前後深度約 1.4 公尺（組員模組規格，唯讀參考）。
// 最高點約 11.5^2 / (2*30) = 2.20 公尺，比箱頂高約 1.0 公尺；
// 滯空時間約 2*11.5/30 = 0.77 秒，其中底部高於箱頂約 0.52 秒，
// 以初始速度 8 公尺／秒可前進約 4.1 公尺，遠大於箱子深度 1.4
// 加上角色深度 0.44（合計約 1.84 公尺），跳起時機有充足容錯。
#define PLAYER_JUMP_VELOCITY 11.5f
#define PLAYER_GRAVITY       30.0f

// 滑行持續時間（秒），時間到自動恢復站立。
#define PLAYER_SLIDE_DURATION 0.8f

// 空中按下滑行時的快速下落速度（公尺／秒，負值表示向下）。
#define PLAYER_FAST_FALL_SPEED (-15.0f)

// 奔跑週期推進速度（弧度／秒）：sin 完整一圈約 0.52 秒，左右腳各踏一步。
#define PLAYER_RUN_CYCLE_SPEED 12.0f

// 碰撞反應持續時間（秒）：期間後仰倒地並閃爍，且暫停操作輸入。
#define PLAYER_HIT_DURATION 0.6f

// 垂直速度、滑行剩餘時間、奔跑動畫週期與碰撞反應剩餘時間。
// Player 結構（由隊長維護的 game.h 定義）沒有存放這些數值的欄位，
// 而遊戲只有一名角色，所以放在本模組內保存；InitPlayer 會重置它們。
static float verticalVelocity = 0.0f;
static float slideTimeLeft = 0.0f;
static float runCycle = 0.0f;
static float hitTimeLeft = 0.0f;

// 最近一次 UpdatePlayer 的事件旗標，下一次更新開始時清除（供音效／UI 查詢）。
static bool jumpStartedEvent = false;
static bool landedEvent = false;
static bool slideStartedEvent = false;

// 開始滑行：設定變矮的碰撞盒並重新計時，同時記錄「滑行開始」事件。
// 若在空中按下，則改為快速下落，落地後在剩餘時間內繼續滑行。
static void StartSlide(Player *player)
{
    slideTimeLeft = PLAYER_SLIDE_DURATION;
    slideStartedEvent = true;
    player->size.y = PLAYER_SLIDING_HEIGHT;
    if (player->position.y > 0.0f && verticalVelocity > PLAYER_FAST_FALL_SPEED) {
        verticalVelocity = PLAYER_FAST_FALL_SPEED;
    }
}

// 取消滑行：恢復站立高度並清除計時。
static void CancelSlide(Player *player)
{
    slideTimeLeft = 0.0f;
    player->size.y = PLAYER_STANDING_HEIGHT;
}

void InitPlayer(Player *player)
{
    if (player == NULL) {
        return;
    }
    verticalVelocity = 0.0f;
    slideTimeLeft = 0.0f;
    runCycle = 0.0f;
    hitTimeLeft = 0.0f;
    jumpStartedEvent = false;
    landedEvent = false;
    slideStartedEvent = false;
    player->lane = 1;
    player->position = (Vector3){LaneX(player->lane), 0.0f, 0.0f};
    player->size = (Vector3){0.8f, PLAYER_STANDING_HEIGHT, PLAYER_COLLISION_DEPTH};
}

void UpdatePlayer(Player *player, float dt)
{
    if (player == NULL) {
        return;
    }
    if (dt < 0.0f) {
        dt = 0.0f;
    }
    // 地面為 Y = 0，角色不應被留在地面以下。
    if (player->position.y < 0.0f) {
        player->position.y = 0.0f;
        verticalVelocity = 0.0f;
    }

    // 新的一幀先清除事件旗標，本幀發生的事件會在各步驟重新設定。
    jumpStartedEvent = false;
    landedEvent = false;
    slideStartedEvent = false;
    // 本幀開始若處於碰撞反應，先不接受新的操作輸入（計時與物理仍會更新）。
    bool hitWasActive = hitTimeLeft > 0.0f;

    // 1. 三跑道切換：A／左方向鍵向左、D／右方向鍵向右，並限制在 0～2 號跑道。
    if (player->lane < 0) {
        player->lane = 0;
    }
    if (player->lane > LANE_COUNT - 1) {
        player->lane = LANE_COUNT - 1;
    }

    int laneDirection = 0;
    if (!hitWasActive && (IsKeyPressed(KEY_A) || IsKeyPressed(KEY_LEFT))) {
        laneDirection--;
    }
    if (!hitWasActive && (IsKeyPressed(KEY_D) || IsKeyPressed(KEY_RIGHT))) {
        laneDirection++;
    }
    player->lane += laneDirection;
    if (player->lane < 0) {
        player->lane = 0;
    }
    if (player->lane > LANE_COUNT - 1) {
        player->lane = LANE_COUNT - 1;
    }

    // 平滑靠近目標 X：用 LaneX() 取得 -3、0、3，不超過本幀可走的距離，
    // 接近時直接對齊目標，避免來回震盪或永遠到不了目標。
    float targetX = LaneX(player->lane);
    float maxStep = LANE_SWITCH_SPEED * dt;
    if (player->position.x + maxStep < targetX) {
        player->position.x += maxStep;
    } else if (player->position.x - maxStep > targetX) {
        player->position.x -= maxStep;
    } else {
        player->position.x = targetX;
    }

    // 2. 滑行輸入（S／下方向鍵）：先處理，之後的跳躍可以取消滑行。
    if (!hitWasActive && (IsKeyPressed(KEY_S) || IsKeyPressed(KEY_DOWN))) {
        StartSlide(player);
    }

    // 3. 跳躍輸入（W／空白鍵／上方向鍵）：僅在地面可跳，空中不能二段跳。
    if (!hitWasActive && (IsKeyPressed(KEY_W) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_UP))) {
        if (player->position.y <= 0.0f) {
            CancelSlide(player);
            verticalVelocity = PLAYER_JUMP_VELOCITY;
            jumpStartedEvent = true;
        }
    }

    // 4. 重力與落地：用本幀起訖速度的平均值移動（等同先扣重力再乘 dt 的梯形積分），
    //    最高點與滯空時間接近理論值、不隨幀率明顯偏差；低於地面時停在 Y = 0。
    if (player->position.y > 0.0f || verticalVelocity != 0.0f) {
        float yBefore = player->position.y;
        float vyBefore = verticalVelocity;
        verticalVelocity -= PLAYER_GRAVITY * dt;
        player->position.y += vyBefore * dt - 0.5f * PLAYER_GRAVITY * dt * dt;
        if (player->position.y <= 0.0f) {
            player->position.y = 0.0f;
            verticalVelocity = 0.0f;
            if (yBefore > 0.0f) {
                landedEvent = true;
            }
        }
    }

    // 5. 滑行計時：時間走完自動恢復站立；尚未走完維持變矮的高度。
    //    PlayerBounds 依目前 size 計算，所以碰撞盒會跟著即時變化。
    if (slideTimeLeft > 0.0f) {
        slideTimeLeft -= dt;
        if (slideTimeLeft <= 0.0f) {
            CancelSlide(player);
        } else {
            player->size.y = PLAYER_SLIDING_HEIGHT;
        }
    }

    // 6. 碰撞反應計時：時間走完自動結束，之後恢復奔跑／跳躍姿勢。
    if (hitTimeLeft > 0.0f) {
        hitTimeLeft -= dt;
        if (hitTimeLeft < 0.0f) {
            hitTimeLeft = 0.0f;
        }
    }

    // 7. 奔跑動畫週期：僅著地奔跑時推進（滑行、跳躍與碰撞反應時暫停擺動）。
    //    DrawPlayer 以 sin(runCycle) 計算左右手腳的前後擺動，暫停時週期不會累加。
    if (hitTimeLeft <= 0.0f && slideTimeLeft <= 0.0f &&
        player->position.y <= 0.0f && verticalVelocity == 0.0f) {
        runCycle += PLAYER_RUN_CYCLE_SPEED * dt;
    }
}

void UpdatePlayerInGame(Game *game, float dt)
{
    if (game == NULL) {
        return;
    }
    // 僅在 GAME_RUNNING 接收操作；GAME_MENU、GAME_PAUSED、GAME_OVER 皆不更新，
    // 並清除事件旗標，避免暫停期間誤播「剛跳起／剛落地」的音效。
    if (game->state != GAME_RUNNING) {
        jumpStartedEvent = false;
        landedEvent = false;
        slideStartedEvent = false;
        return;
    }
    UpdatePlayer(&game->player, dt);
}

// ---- 狀態查詢與事件旗標 ----
// 注意：除了位置可由 Player 直接查詢外，其餘速度／計時存放在模組內，
// 本遊戲只有一名角色，且 InitPlayer 會重置全部狀態。

bool IsPlayerJumping(const Player *player)
{
    return player != NULL && (player->position.y > 0.0f || verticalVelocity > 0.0f);
}

bool IsPlayerSliding(const Player *player)
{
    if (player == NULL) {
        return false;
    }
    // 正常經滑行流程時計時 > 0 且高度變矮；高度欄位可作為直接設定的備援判準。
    return slideTimeLeft > 0.0f ||
           (player->size.y > 0.05f && player->size.y < PLAYER_STANDING_HEIGHT * 0.75f);
}

bool IsPlayerGrounded(const Player *player)
{
    return player != NULL && player->position.y <= 0.0f && verticalVelocity <= 0.0f;
}

bool IsPlayerHit(const Player *player)
{
    return player != NULL && hitTimeLeft > 0.0f;
}

PlayerAction GetPlayerAction(const Player *player)
{
    if (player == NULL) {
        return PLAYER_ACTION_IDLE;
    }
    if (IsPlayerHit(player)) {
        return PLAYER_ACTION_HIT;
    }
    if (IsPlayerSliding(player)) {
        return PLAYER_ACTION_SLIDING;
    }
    if (IsPlayerJumping(player)) {
        return PLAYER_ACTION_JUMPING;
    }
    return PLAYER_ACTION_RUNNING;
}

PlayerAction GetPlayerActionInGame(const Game *game)
{
    if (game == NULL || game->state != GAME_RUNNING) {
        return PLAYER_ACTION_IDLE;
    }
    return GetPlayerAction(&game->player);
}

bool WasPlayerJumpStarted(const Player *player)
{
    return player != NULL && jumpStartedEvent;
}

bool WasPlayerLanded(const Player *player)
{
    return player != NULL && landedEvent;
}

bool WasPlayerSlideStarted(const Player *player)
{
    return player != NULL && slideStartedEvent;
}

// ---- 碰撞反應與重置 ----

void TriggerPlayerHit(Player *player)
{
    if (player == NULL) {
        return;
    }
    // 被撞時先退出滑行（碰撞盒恢復站立高度），再開始後仰閃爍反應計時。
    CancelSlide(player);
    hitTimeLeft = PLAYER_HIT_DURATION;
}

void ResetPlayerHit(Player *player)
{
    if (player == NULL) {
        return;
    }
    hitTimeLeft = 0.0f;
}

void ResetPlayerAnimation(Player *player)
{
    if (player == NULL) {
        return;
    }
    runCycle = 0.0f;
    hitTimeLeft = 0.0f;
    jumpStartedEvent = false;
    landedEvent = false;
    slideStartedEvent = false;
}

// ---- 3D 學生角色繪圖（只使用 raylib 基本幾何，不載入外部模型）----
// 座標說明（相對角色腳底中心 position，前進方向為 -Z）：
//  負 X 為角色左側、正 X 為右側（從鏡頭後方看與畫面左右一致），
//  身體各部位以相對偏移量計算，再把小方塊沿所需方向分段鋪成四肢與軀幹，
//  如此在沒有 DrawCubeEx 的 raylib 版本也能畫出斜向擺動的手腳。

// 角色配色：皮膚、頭髮、NTNU 學生上衣（白）、長褲（深藍）與書包（紅）。
typedef struct {
    Color skin;
    Color hair;
    Color shirt;
    Color pants;
    Color backpack;
    Color backpackPocket;
    Color shoe;
    Color trim; // 書包帶／腰帶等深色邊飾
} PlayerPalette;

// 站立姿勢的參數（由 DrawPlayer 依奔跑週期或跳躍／碰撞狀態填入）。
typedef struct {
    float leanBack;        // 身體後仰角度（弧度）：正值向後（+Z）、負值向前傾
    float crouchY;         // 額外壓低量（公尺）：碰撞反應時蹲低倒地
    float bobY;            // 奔跑上下起伏（公尺）
    float armAngleLeft;    // 左手前後擺角（弧度）：正值向前（-Z）
    float armAngleRight;   // 右手前後擺角
    float thighAngleLeft;  // 左大腿擺角
    float shinAngleLeft;   // 左小腿擺角（與大腿差越多表示膝越彎）
    float thighAngleRight; // 右大腿擺角
    float shinAngleRight;  // 右小腿擺角
    bool armsUp;           // true 時雙手舉起（跳躍姿勢），忽略手臂擺角
    PlayerPalette colors;
} PlayerPose;

static PlayerPalette NormalPalette(void)
{
    PlayerPalette colors;
    colors.skin = (Color){232, 190, 155, 255};
    colors.hair = (Color){45, 32, 24, 255};
    colors.shirt = WHITE;
    colors.pants = (Color){35, 45, 95, 255};
    colors.backpack = (Color){200, 45, 45, 255};
    colors.backpackPocket = ORANGE;
    colors.shoe = (Color){240, 240, 240, 255};
    colors.trim = (Color){30, 30, 35, 255};
    return colors;
}

// 碰撞閃爍時的紅色調配色，與正常配色交替出現。
static PlayerPalette FlashPalette(void)
{
    PlayerPalette colors;
    colors.skin = (Color){255, 175, 155, 255};
    colors.hair = (Color){45, 32, 24, 255};
    colors.shirt = (Color){255, 100, 100, 255};
    colors.pants = (Color){165, 75, 80, 255};
    colors.backpack = (Color){255, 170, 60, 255};
    colors.backpackPocket = (Color){255, 100, 100, 255};
    colors.shoe = (Color){255, 200, 180, 255};
    colors.trim = (Color){120, 40, 40, 255};
    return colors;
}

// 在原點之上加相對偏移，得到世界座標。
static Vector3 AddOffset(Vector3 origin, float x, float y, float z)
{
    return (Vector3){origin.x + x, origin.y + y, origin.z + z};
}

// 從起點沿方向走 dist 距離後的點。
static Vector3 PointAlong(Vector3 start, Vector3 direction, float dist)
{
    return (Vector3){
        start.x + direction.x * dist,
        start.y + direction.y * dist,
        start.z + direction.z * dist
    };
}

// 向下方向隨擺角偏轉：angle = 0 表示垂直向下，正值表示往前（-Z）。
static Vector3 DownDirection(float angleRad)
{
    return (Vector3){0.0f, -cosf(angleRad), -sinf(angleRad)};
}

// 向上方向隨後仰角偏轉：leanBack = 0 表示垂直向上，正值表示往後（+Z）。
static Vector3 UpDirection(float leanBackRad)
{
    return (Vector3){0.0f, cosf(leanBackRad), sinf(leanBackRad)};
}

// 後背方向（垂直於身體向上方向，朝角色背後 +Z 的一側）。
static Vector3 BackDirection(float leanBackRad)
{
    return (Vector3){0.0f, -sinf(leanBackRad), cosf(leanBackRad)};
}

// 沿方向鋪 4 段小方塊，組成一條斜向肢體／軀幹（方塊本身仍是軸對齊的）。
static void DrawSegments(Vector3 start, Vector3 direction, float length,
                         Vector3 pieceSize, Color color)
{
    const int pieces = 4;
    int i;
    for (i = 0; i < pieces; i++) {
        float t = ((float)i + 0.5f) / (float)pieces;
        DrawCubeV(PointAlong(start, direction, length * t), pieceSize, color);
    }
}

// 在腳踝處畫一雙鞋（鞋頭朝前 -Z）。
static void DrawShoe(Vector3 ankle, Color color)
{
    DrawCubeV(AddOffset(ankle, 0.0f, 0.02f, -0.05f),
              (Vector3){0.20f, 0.10f, 0.30f}, color);
}

// 沿指定方向畫一隻手臂：上臂（制服袖）＋前臂（皮膚）＋手掌球體。
static void DrawArmAlong(Vector3 shoulder, Vector3 direction, PlayerPalette colors)
{
    Vector3 elbow = PointAlong(shoulder, direction, 0.26f);
    Vector3 hand = PointAlong(elbow, direction, 0.30f);
    DrawSegments(shoulder, direction, 0.26f, (Vector3){0.18f, 0.17f, 0.18f}, colors.shirt);
    DrawSegments(elbow, direction, 0.30f, (Vector3){0.15f, 0.16f, 0.15f}, colors.skin);
    DrawSphere(hand, 0.075f, colors.skin);
}

// 雙臂舉起時的手臂：往外上方斜舉，袖子在下段、皮膚在上段。
static void DrawRaisedArm(Vector3 shoulder, float side, PlayerPalette colors)
{
    Vector3 direction = {0.72f * side, 0.72f, -0.12f};
    DrawArmAlong(shoulder, direction, colors);
}

// 一條腿：大腿（長褲）＋小腿（長褲）＋鞋；擺角即膝蓋彎曲程度的來源。
static void DrawLeg(Vector3 hip, float thighAngle, float shinAngle, PlayerPalette colors)
{
    Vector3 thighDir = DownDirection(thighAngle);
    Vector3 shinDir = DownDirection(shinAngle);
    Vector3 knee = PointAlong(hip, thighDir, 0.38f);
    Vector3 ankle = PointAlong(knee, shinDir, 0.36f);
    DrawSegments(hip, thighDir, 0.38f, (Vector3){0.24f, 0.20f, 0.26f}, colors.pants);
    DrawSegments(knee, shinDir, 0.36f, (Vector3){0.21f, 0.19f, 0.23f}, colors.pants);
    DrawShoe(ankle, colors.shoe);
}

// 頭部：皮膚球體＋往後上偏移的頭髮球體＋耳朵與眼睛（眼睛朝角色前方 -Z）。
static void DrawHead(Vector3 center, Vector3 upDir, Vector3 backDir, PlayerPalette colors)
{
    Vector3 hairCenter = PointAlong(PointAlong(center, upDir, 0.07f), backDir, 0.06f);
    Vector3 eyeBase = PointAlong(PointAlong(center, upDir, 0.02f), backDir, -0.205f);
    DrawSphere(center, 0.23f, colors.skin);
    DrawSphere(hairCenter, 0.245f, colors.hair);
    DrawSphere(AddOffset(center, -0.23f, -0.03f, 0.0f), 0.065f, colors.skin);
    DrawSphere(AddOffset(center, 0.23f, -0.03f, 0.0f), 0.065f, colors.skin);
    DrawSphere(AddOffset(eyeBase, -0.085f, 0.0f, 0.0f), 0.025f, colors.trim);
    DrawSphere(AddOffset(eyeBase, 0.085f, 0.0f, 0.0f), 0.025f, colors.trim);
}

// 背包本體、前方口袋、頂部蓋片與兩條外側束帶（皆相對背包中心與背後方向）。
static void DrawBackpack(Vector3 packCenter, Vector3 upDir, Vector3 backDir,
                         PlayerPalette colors)
{
    Vector3 pocketCenter = PointAlong(packCenter, backDir, 0.13f);
    Vector3 flapCenter = PointAlong(packCenter, upDir, 0.27f);
    Vector3 strapBase = PointAlong(packCenter, backDir, 0.115f);
    DrawCubeV(packCenter, (Vector3){0.44f, 0.52f, 0.20f}, colors.backpack);
    DrawCubeV(pocketCenter, (Vector3){0.30f, 0.24f, 0.07f}, colors.backpackPocket);
    DrawCubeV(flapCenter, (Vector3){0.46f, 0.11f, 0.23f}, colors.backpackPocket);
    DrawCubeV(AddOffset(strapBase, -0.12f, 0.0f, 0.0f),
              (Vector3){0.07f, 0.50f, 0.04f}, colors.trim);
    DrawCubeV(AddOffset(strapBase, 0.12f, 0.0f, 0.0f),
              (Vector3){0.07f, 0.50f, 0.04f}, colors.trim);
}

// 直立類姿勢（奔跑／跳躍／碰撞反應）：共用身體結構，只改變姿勢參數。
static void DrawUprightPlayer(const Player *player, const PlayerPose *pose)
{
    PlayerPalette colors = pose->colors;
    Vector3 base = player->position;
    Vector3 upDir = UpDirection(pose->leanBack);
    Vector3 backDir = BackDirection(pose->leanBack);
    float hipY = 0.80f + pose->bobY - pose->crouchY;
    Vector3 hipCenter = AddOffset(base, 0.0f, hipY, 0.0f);
    Vector3 torsoStart = PointAlong(hipCenter, upDir, 0.05f);
    Vector3 chestTop = PointAlong(hipCenter, upDir, 0.52f);
    Vector3 neckCenter = PointAlong(hipCenter, upDir, 0.59f);
    Vector3 headCenter = PointAlong(hipCenter, upDir, 0.74f);
    Vector3 packCenter = PointAlong(PointAlong(hipCenter, upDir, 0.30f), backDir, 0.27f);
    Vector3 collarCenter = PointAlong(hipCenter, upDir, 0.52f);
    Vector3 shoulderLeft = AddOffset(chestTop, -0.36f, -0.02f, 0.0f);
    Vector3 shoulderRight = AddOffset(chestTop, 0.36f, -0.02f, 0.0f);
    Vector3 hipLeft = AddOffset(hipCenter, -0.16f, -0.04f, 0.0f);
    Vector3 hipRight = AddOffset(hipCenter, 0.16f, -0.04f, 0.0f);

    // 長褲骨盆與腰帶、制服上衣（軀幹沿後仰方向分段鋪成）、衣領與脖子。
    DrawCubeV(hipCenter, (Vector3){0.52f, 0.26f, 0.33f}, colors.pants);
    DrawCubeV(PointAlong(hipCenter, upDir, 0.14f), (Vector3){0.54f, 0.09f, 0.35f}, colors.trim);
    DrawSegments(torsoStart, upDir, 0.47f, (Vector3){0.57f, 0.26f, 0.34f}, colors.shirt);
    DrawCubeV(collarCenter, (Vector3){0.34f, 0.10f, 0.26f}, colors.trim);
    DrawCubeV(neckCenter, (Vector3){0.16f, 0.16f, 0.16f}, colors.skin);

    // 書包背在背後（+Z，朝鏡頭方向）。
    DrawBackpack(packCenter, upDir, backDir, colors);

    // 手臂：舉起（跳躍）或隨奔跑週期前後擺動。
    if (pose->armsUp) {
        DrawRaisedArm(shoulderLeft, -1.0f, colors);
        DrawRaisedArm(shoulderRight, 1.0f, colors);
    } else {
        DrawArmAlong(shoulderLeft, DownDirection(pose->armAngleLeft), colors);
        DrawArmAlong(shoulderRight, DownDirection(pose->armAngleRight), colors);
    }

    // 雙腿：大腿＋小腿＋鞋。
    DrawLeg(hipLeft, pose->thighAngleLeft, pose->shinAngleLeft, colors);
    DrawLeg(hipRight, pose->thighAngleRight, pose->shinAngleRight, colors);

    // 頭部與頭髮。
    DrawHead(headCenter, upDir, backDir, colors);
}

// 滑行姿勢：身體後仰壓低、雙腿向前伸直貼近地面、雙手向後拖地。
// 整體高度控制在滑行碰撞盒（0.9 公尺）內。
static void DrawSlidePlayer(const Player *player, PlayerPalette colors)
{
    Vector3 base = player->position;
    Vector3 upDir = UpDirection(0.95f);
    Vector3 backDir = BackDirection(0.95f);
    Vector3 hipCenter = AddOffset(base, 0.0f, 0.28f, 0.10f);
    Vector3 torsoStart = PointAlong(hipCenter, upDir, 0.04f);
    Vector3 chestTop = PointAlong(hipCenter, upDir, 0.50f);
    Vector3 headCenter = PointAlong(hipCenter, upDir, 0.64f);
    Vector3 packCenter = PointAlong(PointAlong(hipCenter, upDir, 0.32f), backDir, 0.24f);
    Vector3 shoulderLeft = AddOffset(chestTop, -0.36f, -0.02f, 0.0f);
    Vector3 shoulderRight = AddOffset(chestTop, 0.36f, -0.02f, 0.0f);
    Vector3 hipLeft = AddOffset(hipCenter, -0.16f, -0.02f, -0.05f);
    Vector3 hipRight = AddOffset(hipCenter, 0.16f, -0.02f, -0.05f);

    // 長褲骨盆、上衣軀幹（向後仰斜鋪）、衣領、脖子與低姿勢書包。
    DrawCubeV(hipCenter, (Vector3){0.52f, 0.24f, 0.33f}, colors.pants);
    DrawSegments(torsoStart, upDir, 0.46f, (Vector3){0.57f, 0.26f, 0.34f}, colors.shirt);
    DrawCubeV(PointAlong(hipCenter, upDir, 0.50f), (Vector3){0.34f, 0.10f, 0.26f}, colors.trim);
    DrawCubeV(PointAlong(hipCenter, upDir, 0.57f), (Vector3){0.16f, 0.16f, 0.16f}, colors.skin);
    DrawBackpack(packCenter, upDir, backDir, colors);

    // 雙手向後下方拖地平衡。
    DrawArmAlong(shoulderLeft, DownDirection(-0.55f), colors);
    DrawArmAlong(shoulderRight, DownDirection(-0.55f), colors);

    // 雙腿向前伸直：大腿 0.40 公尺後接同向小腿，鞋子在最前端。
    DrawLeg(hipLeft, 1.25f, 1.35f, colors);
    DrawLeg(hipRight, 1.25f, 1.35f, colors);

    // 壓低的頭部。
    DrawHead(headCenter, upDir, backDir, colors);
}

void DrawPlayer(const Player *player)
{
    if (player == NULL) {
        return;
    }

    PlayerPose pose = {0};

    // 碰撞反應：後仰倒地、雙手張開、雙腿前後交錯，並每 0.12 秒閃爍配色。
    if (IsPlayerHit(player)) {
        bool flash = ((int)(hitTimeLeft / 0.12f) % 2) == 0;
        pose.leanBack = 0.80f;
        pose.crouchY = 0.16f;
        pose.armAngleLeft = -1.0f;
        pose.armAngleRight = 0.55f;
        pose.thighAngleLeft = 0.30f;
        pose.shinAngleLeft = 0.05f;
        pose.thighAngleRight = -0.35f;
        pose.shinAngleRight = -0.75f;
        pose.colors = flash ? FlashPalette() : NormalPalette();
        DrawUprightPlayer(player, &pose);
        return;
    }

    // 滑行：專用低姿勢畫法，高度與 PlayerBounds（0.9 公尺）同步。
    if (IsPlayerSliding(player)) {
        DrawSlidePlayer(player, NormalPalette());
        return;
    }

    // 跳躍：雙手舉起，左膝微屈收起、右腿向後伸展的跳躍姿勢。
    if (IsPlayerJumping(player)) {
        pose.leanBack = -0.08f;
        pose.crouchY = 0.02f;
        pose.armsUp = true;
        pose.thighAngleLeft = 0.55f;
        pose.shinAngleLeft = -0.25f;
        pose.thighAngleRight = -0.30f;
        pose.shinAngleRight = -0.55f;
        pose.colors = NormalPalette();
        DrawUprightPlayer(player, &pose);
        return;
    }

    // 奔跑：左右手腳反相前後擺動，膝蓋彎曲量隨擺動相位變化，並有輕微上下起伏。
    {
        float swing = sinf(runCycle);
        float absSwing = swing >= 0.0f ? swing : -swing;
        pose.leanBack = -0.10f;
        pose.crouchY = 0.03f;
        pose.bobY = 0.035f * absSwing;
        pose.armAngleLeft = -0.60f * swing;
        pose.armAngleRight = 0.60f * swing;
        pose.thighAngleLeft = 0.65f * swing;
        pose.shinAngleLeft = pose.thighAngleLeft - (0.45f - 0.30f * swing);
        pose.thighAngleRight = -0.65f * swing;
        pose.shinAngleRight = pose.thighAngleRight - (0.45f + 0.30f * swing);
        pose.colors = NormalPalette();
        DrawUprightPlayer(player, &pose);
    }
}

BoundingBox PlayerBounds(const Player *player)
{
    if (player == NULL) {
        return (BoundingBox){{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};
    }
    // 依呼叫當下的位置與大小計算，不儲存舊盒：換道、跳躍、滑行後都會更新。
    // 底部直接使用腳底座標 p.y，不往地面以下延伸；跳躍時底部就是離地的腳底高度，
    // 因此正確越過紙箱頂部（1.2 公尺）需要腳底高於箱頂，碰撞判定與畫面一致。
    // 深度以身體核心為上限（PLAYER_COLLISION_DEPTH），並以腳底中心為中心前後對稱：
    // 即使角色以舊的較深 size 建立，書包與擺動腳跟也不會擴大碰撞盒提前勾到箱子。
    Vector3 p = player->position;
    float halfWidth = player->size.x / 2.0f;
    float depth = player->size.z;
    if (depth > PLAYER_COLLISION_DEPTH) {
        depth = PLAYER_COLLISION_DEPTH;
    }
    if (depth < 0.0f) {
        depth = 0.0f;
    }
    float halfDepth = depth / 2.0f;
    return (BoundingBox){
        {p.x - halfWidth, p.y, p.z - halfDepth},
        {p.x + halfWidth, p.y + player->size.y, p.z + halfDepth}
    };
}
