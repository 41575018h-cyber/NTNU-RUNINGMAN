#include "player.h"

#include "rlgl.h"   // rlPushMatrix／rlRotatef／rlPopMatrix（階層骨架父子矩陣變換）

#include <stddef.h> // NULL
#include <math.h>   // sinf、cosf、isfinite（擺動計算與速度檢查）

// 站立與滑行時的碰撞盒高度（公尺）。滑行時大幅壓低至 0.60，才能鑽過高架障礙物。
#define PLAYER_STANDING_HEIGHT 1.8f
#define PLAYER_SLIDING_HEIGHT  0.60f

// 碰撞盒前後深度（公尺）：軀幹深度約 0.34，左右兩側各留約 0.05，
// 只包住身體核心，不包含擺動中的腳跟，避免提前勾到箱子。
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

// 滑行持續時間（秒），時間到自動恢復站立；低矮碰撞盒維持此完整時間，不因視覺加速而縮短。
#define PLAYER_SLIDE_DURATION 0.8f
// 起跳前的微蹲蓄力時間（秒）：按下跳躍後先蹲約 0.05 秒再離地（Anticipation）。
#define PLAYER_JUMP_ANTICIPATION 0.05f

// 奔跑週期推進速度（弧度／秒，隨目前遊戲速度連動）：每提高 1 公尺／秒增加 1.5，
// 初始速度 8 時為 12 弧度／秒（sin 完整一圈約 0.52 秒，左右腳各踏一步）；
// 全部以 dt 累加相位，因此擺動結果與幀率無關。
#define PLAYER_RUN_CYCLE_PER_SPEED 1.5f
// 換道側傾（Roll）：最大約 18 度，到達目標跑道後平滑回正。
#define PLAYER_LANE_ROLL_MAX  0.32f
#define PLAYER_LANE_ROLL_RATE 1.8f // 弧度／秒（追趕目標側傾的速度）

// 落地緩衝時間（秒）：觸地瞬間吸震下沉約 0.13 秒後平滑接回奔跑。
#define PLAYER_LAND_DURATION 0.13f

// 全關節指數平滑時間常數（秒）：每幀 current += (target-current)*(1-exp(-dt/tau))，
// 約 0.12 秒達 95% 目標，動作切換（滑行起身／落地接跑步）不瞬移、四肢與高度順暢回彈。
#define PLAYER_RIG_SMOOTH_TAU 0.04f
// 碰撞反應持續時間（秒）：期間後仰倒地並閃爍，且暫停操作輸入。
#define PLAYER_HIT_DURATION 0.6f

// 純幾何角色配色：暖膚色、極深咖啡色短髮、白色短袖T恤（領口／下襬／袖口藍灰飾邊）、
// 藍色牛仔長褲、白色運動鞋（淺灰鞋底、紅褐鞋帶與側條紋）；背上掛黑色書包（不計入碰撞盒深度）。
typedef struct {
    Color skin;      // 自然暖皮膚色 (242,194,158)
    Color hair;      // 極深咖啡色 (24,14,8)
    Color shirt;     // 白色短袖T恤 (242,244,248)
    Color denim;     // T恤領口／下襬／袖口藍灰飾邊 (96,116,152)
    Color pants;     // 藍色牛仔長褲 (52,78,130)
    Color shoe;      // 白色鞋面 (242,242,240)
    Color shoeSole;  // 布鞋底整體灰色 (158,158,156)
    Color trim;      // 眼睛與鞋跟提環深色 (42,32,26)
    Color zipper;    // 銀色拉鍊 (185,190,195)
    Color backpack;  // 黑色書包主色 (22,22,28)，各部位以 ShadeColor 分層
} PlayerPalette;

// 階層骨架姿勢（每一幀平滑趨近的目標／目前值）：
// 骨盆 Root（高度＋俯仰／偏航／側傾）-> 胸腔 Spine（俯仰／偏航／側傾）-> 頸／頭、雙肩->肘->手；
// 骨盆 -> 雙髖->膝->踝。角度單位為度，沿用舊慣例：
//  向下肢體（手臂、大腿）正角度朝前（-Z）；肘正值前臂向前彎；膝負值小腿向後彎（-值大小為彎曲量）；
//  躀幹（向上生長）俯仰負值為前傾、正值為後仰；頭部俯仰正值為抬頭（補償軀幹前傾、保持注視前方）。
typedef struct {
    float pelvisHeight;      // 骨盆高度（公尺，直立約 0.98、滑行貼地約 0.35）
    float pelvisPitchDeg;    // 骨盆俯仰：負前傾、正後仰
    float pelvisYawDeg;      // 骨盆偏航（Y 軸扭轉，正值左側朝前）
    float pelvisRollDeg;     // 骨盆側傾（Z 軸）
    float torsoPitchDeg;     // 胸腔俯仰：負前傾、正後仰
    float torsoYawDeg;       // 胸腔偏航（與骨盆反向 Counter-Rotation）
    float torsoRollDeg;      // 胸腔側傾
    float headPitchDeg;      // 頭部俯仰：正抬頭、負低頭
    float headYawDeg;        // 頭部偏航
    float shoulderLeftDeg;   // 左肩俯仰：正向前擺
    float shoulderRightDeg;  // 右肩俯仰
    float shoulderOutLeftDeg;  // 左肩外展（Z 軸，越過中線內收時趨近 0）
    float shoulderOutRightDeg; // 右肩外展
    float elbowLeftDeg;      // 左肘相對角：正前臂向前彎（奔跑約 80～105）
    float elbowRightDeg;     // 右肘相對角
    float hipLeftDeg;        // 左髖俯仰：正大腿前抬
    float hipRightDeg;       // 右髖俯仰
    float kneeLeftDeg;       // 左膝相對角：負小腿向後彎（-值為彎曲量）
    float kneeRightDeg;      // 右膝相對角
    float ankleLeftDeg;      // 左踝相對角：正蹬地勾腳背（腳尖下）、負著地勾腳尖上
    float ankleRightDeg;     // 右踝相對角
    float scaleY;            // 全身彈性拉伸（0 表示 1）
    float scaleXZ;           // 全身橫向擠壓（0 表示 1）
    PlayerPalette colors;    // 目前幀配色（碰撞閃爍時瞬間切換，不平滑）
} PlayerRigPose;

// 目前實際（已平滑）骨架姿勢與有效旗標；Player 結構無此欄位（game.h 不可改），故放模組靜態。
static PlayerRigPose currentRigPose;
static bool rigPoseValid = false;
// 前置宣告：實作在繪圖區段（需要配色函式），由 UpdatePlayer 每幀呼叫。
static void UpdateRigPoseSmoothing(const Player *player, float dt);
// 垂直速度、滑行剩餘時間、奔跑動畫週期、碰撞反應剩餘時間、
// 目前奔跑動畫速度與換道側傾角（弧度，正值表示上半身向右 +X 傾）。
// Player 結構（由隊長維護的 game.h 定義）沒有存放這些數值的欄位，
// 而遊戲只有一名角色，所以放在本模組內保存；InitPlayer 會重置它們。
static float verticalVelocity = 0.0f;
static float slideTimeLeft = 0.0f;
static float runCycle = 0.0f;
static float hitTimeLeft = 0.0f;
static float currentRunSpeed = RUN_SPEED;
static float laneRoll = 0.0f;
static float landTimeLeft = 0.0f; // 落地緩衝剩餘時間
static float slideBlend = 0.0f;   // 滑行姿勢混合值：0 為直立、1 為完整側身滑剷（以 dt 平滑趨近）
static float airTime = 0.0f;      // 離地累計時間（秒），供空中手腳平衡微抖使用，著地即歸零

static float jumpAnticipationLeft = 0.0f; // 起跳前微蹲蓄力的剩餘時間

// 把數值限制在 [minValue, maxValue] 之間（速度、側傾與擺幅共用）。
static float ClampFloat(float value, float minValue, float maxValue)
{
    if (value < minValue) {
        return minValue;
    }
    if (value > maxValue) {
        return maxValue;
    }
    return value;
}

void SetPlayerRunSpeed(float speed)
{
    if (!isfinite(speed)) {
        return;
    }
    currentRunSpeed = ClampFloat(speed, 1.0f, 24.0f);
}

float GetPlayerRunSpeed(void)
{
    return currentRunSpeed;
}

// 線性插值：t = 0 回傳 a、t = 1 回傳 b（滑行姿勢與陰影形變以 dt 混合時使用）。
static float LerpFloat(float a, float b, float t)
{
    return a + (b - a) * t;
}

// 最近一次 UpdatePlayer 的事件旗標，下一次更新開始時清除（供音效／UI 查詢）。
static bool jumpStartedEvent = false;
static bool landedEvent = false;
static bool slideStartedEvent = false;

// 開始滑行：設定變矮的碰撞盒並重新計時，同時記錄「滑行開始」事件。
// 空中按下為 Jump-Cancel：立即中斷上升（垂直速度歸零），之後在空中以雙倍重力
// 急墜（見 UpdatePlayer 重力步驟），觸地時剩餘滑行時間無縫接續側身滑剷。
static void StartSlide(Player *player)
{
    slideTimeLeft = PLAYER_SLIDE_DURATION;
    slideStartedEvent = true;
    player->size.y = PLAYER_SLIDING_HEIGHT;
    jumpAnticipationLeft = 0.0f;
    if (player->position.y > 0.0f && verticalVelocity > 0.0f) {
        verticalVelocity = 0.0f;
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
    airTime = 0.0f;
    hitTimeLeft = 0.0f;
    currentRunSpeed = RUN_SPEED;
    laneRoll = 0.0f;
    landTimeLeft = 0.0f;
    slideBlend = 0.0f;
    jumpAnticipationLeft = 0.0f;
    rigPoseValid = false;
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

    // 換道側傾（Roll）：依與目標跑道的距離差決定想傾的角度（向移動方向傾），
    // 再以固定角速度追趕；到達目標後距離差歸零，側傾便平滑回正。
    // 碰撞反應期間不側傾，直接回到正姿。
    {
        float desiredRoll = hitWasActive
            ? 0.0f
            : ClampFloat((targetX - player->position.x) * 0.11f,
                         -PLAYER_LANE_ROLL_MAX, PLAYER_LANE_ROLL_MAX);
        float rollStep = PLAYER_LANE_ROLL_RATE * dt;
        if (laneRoll < desiredRoll - rollStep) {
            laneRoll += rollStep;
        } else if (laneRoll > desiredRoll + rollStep) {
            laneRoll -= rollStep;
        } else {
            laneRoll = desiredRoll;
        }
    }

    // 2. 滑行輸入（S／下方向鍵）：先處理，之後的跳躍可以取消滑行。
    if (!hitWasActive && (IsKeyPressed(KEY_S) || IsKeyPressed(KEY_DOWN))) {
        StartSlide(player);
    }

    // 3. 跳躍輸入（W／空白鍵／上方向鍵）：僅在地面可跳，空中不能二段跳。
    //    按下先進入約 0.05 秒微蹲蓄力（見步驟 6b 計時結束時才真正離地）。
    if (!hitWasActive && (IsKeyPressed(KEY_W) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_UP))) {
        if (player->position.y <= 0.0f && jumpAnticipationLeft <= 0.0f) {
            CancelSlide(player);
            jumpAnticipationLeft = PLAYER_JUMP_ANTICIPATION;
            jumpStartedEvent = true;
        }
    }

    // 4. 重力與落地：用本幀起訖速度的平均值移動（等同先扣重力再乘 dt 的梯形積分），
    //    最高點與滯空時間接近理論值、不隨幀率明顯偏差；低於地面時停在 Y = 0。
    if (player->position.y > 0.0f || verticalVelocity != 0.0f) {
        float yBefore = player->position.y;
        float vyBefore = verticalVelocity;
        // 空中滑行（Jump-Cancel 後）以雙倍重力急墜，觸地後恢復一般重力接續滑行。
        float gravity = (slideTimeLeft > 0.0f && player->position.y > 0.0f)
            ? PLAYER_GRAVITY * 2.0f : PLAYER_GRAVITY;
        // 滯空感：接近最高點（|vy| 小）且非急墜時減輕重力，頂點停留稍久（峰高變化 <2 公分）。
        if (slideTimeLeft <= 0.0f && fabsf(verticalVelocity) < 1.5f) {
            gravity *= 0.65f;
        }
        verticalVelocity -= gravity * dt;
        player->position.y += vyBefore * dt - 0.5f * gravity * dt * dt;
        if (player->position.y <= 0.0f) {
            player->position.y = 0.0f;
            verticalVelocity = 0.0f;
            if (yBefore > 0.0f) {
                landedEvent = true;
                // 觸地進入落地緩衝（除非正在滑行，滑行姿勢優先）。
                if (slideTimeLeft <= 0.0f) {
                    landTimeLeft = PLAYER_LAND_DURATION;
                }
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

    // 6b. 起跳蓄力倒數：時間走完且仍著地時才真正給予跳躍初速（並取消其間的滑行）。
    if (jumpAnticipationLeft > 0.0f) {
        jumpAnticipationLeft -= dt;
        if (jumpAnticipationLeft <= 0.0f) {
            jumpAnticipationLeft = 0.0f;
            if (player->position.y <= 0.0f && hitTimeLeft <= 0.0f) {
                CancelSlide(player);
                verticalVelocity = PLAYER_JUMP_VELOCITY;
                jumpStartedEvent = true;
            }
        }
    }

    // 6c. 落地緩衝計時與滑行姿勢混合值（皆以 dt 平滑趨近，避免瞬間切換）。
    if (landTimeLeft > 0.0f) {
        landTimeLeft -= dt;
        if (landTimeLeft < 0.0f) {
            landTimeLeft = 0.0f;
        }
    }
    {
        float slideTarget = slideTimeLeft > 0.0f ? 1.0f : 0.0f;
        float blendStep = 14.0f * dt; // 滑行混合加速：進入滑鏟更俐落（陰影與姿勢同步）
        if (slideBlend < slideTarget - blendStep) {
            slideBlend += blendStep;
        } else if (slideBlend > slideTarget + blendStep) {
            slideBlend -= blendStep;
        } else {
            slideBlend = slideTarget;
        }
    }
    // 7. 奔跑動畫週期：僅著地奔跑時推進（滑行、跳躍、落地緩衝與碰撞時暫停擺動），
    //    推進量 = 目前遊戲速度換算的角速度 × dt，與幀率無關、隨速度加快。
    //    DrawPlayer 以 sin(runCycle) 計算左右手腳的前後擺動，暫停時週期不會累加。
    if (hitTimeLeft <= 0.0f && slideTimeLeft <= 0.0f && landTimeLeft <= 0.0f &&
        player->position.y <= 0.0f && verticalVelocity == 0.0f) {
        runCycle += currentRunSpeed * PLAYER_RUN_CYCLE_PER_SPEED * dt;
        // 相位超過一圈多就扣掉，避免長時間遊玩後弧度過大造成精度下降。
        while (runCycle > 6.2831855f) {
            runCycle -= 6.2831855f;
        }
    }
    // 空中計時：離地時以 dt 累加（供 BuildTargetPose 的手腳平衡微抖相位），著地歸零。
    if (player->position.y > 0.0f) {
        airTime += dt;
    } else {
        airTime = 0.0f;
    }

    // 8. 全關節平滑：依目前狀態建構目標姿勢後，以指數平滑（tau 約 0.04 秒，
    //    約 0.12 秒達 95%）從目前實際姿勢趨近四肢／骨盆／胸腔全部角度，
    //    因此滑行起身、落地接奔跑、跳躍收腿皆順暢展開，絕無一幀瞬移站直。
    UpdateRigPoseSmoothing(player, dt);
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
    // 同步目前遊戲速度，讓奔跑擺動頻率與幅度隨速度連動（以 dt 推進相位）。
    SetPlayerRunSpeed(game->speed);
    UpdatePlayer(&game->player, dt);
}

// ---- 狀態查詢與事件旗標 ----
// 注意：除了位置可由 Player 直接查詢外，其餘速度／計時存放在模組內，
// 本遊戲只有一名角色，且 InitPlayer 會重置全部狀態。

bool IsPlayerJumping(const Player *player)
{
    // 離地期間的總稱（含上升與下落）；細分上升／下落請用下面兩個查詢。
    return player != NULL && (player->position.y > 0.0f || verticalVelocity > 0.0f);
}

bool IsPlayerRising(const Player *player)
{
    return player != NULL && verticalVelocity > 0.0f;
}

bool IsPlayerFalling(const Player *player)
{
    return player != NULL && player->position.y > 0.0f && verticalVelocity <= 0.0f;
}

bool IsPlayerLanding(const Player *player)
{
    // 緩衝期間若被起跳的垂直速度帶離地面，或已被滑行／碰撞接管，則不算 Landing。
    return player != NULL && landTimeLeft > 0.0f &&
           player->position.y <= 0.0f && verticalVelocity == 0.0f &&
           slideTimeLeft <= 0.0f && hitTimeLeft <= 0.0f;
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
    if (IsPlayerLanding(player)) {
        return PLAYER_ACTION_LANDING;
    }
    if (IsPlayerRising(player)) {
        return PLAYER_ACTION_JUMPING;
    }
    if (IsPlayerFalling(player)) {
        return PLAYER_ACTION_FALLING;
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
    landTimeLeft = 0.0f;
    jumpAnticipationLeft = 0.0f;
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
    airTime = 0.0f;
    hitTimeLeft = 0.0f;
    landTimeLeft = 0.0f;
    jumpAnticipationLeft = 0.0f;
    rigPoseValid = false;
    laneRoll = 0.0f;
    slideBlend = slideTimeLeft > 0.0f ? 1.0f : 0.0f;
    jumpStartedEvent = false;
    landedEvent = false;
    slideStartedEvent = false;
}

// ---- 純幾何階層骨架繪圖（C99 + raylib，不讀取任何外部模型檔案）----
// 座標說明（相對角色腳底中心 position，前進方向為 -Z）：
//  負 X 為角色左側、正 X 為右側（從鏡頭後方看與畫面左右一致）；
//  階層：根（腳底，換道側傾）-> 骨盆 Root（高度／俯仰／偏航／側傾）
//        -> 胸腔 Spine（反向扭轉＋前傾）-> 頸／頭、肩->肘->手；骨盆 -> 髖->膝->踝。
//  每個關節以 rlPushMatrix 建立父子矩陣：平移到關節、旋轉、再畫子肢段（局部座標），
//  故關節彎曲時膠囊與關節球無縫銜接不破洞。總高以站姿鏈長設計為約 1.75 公尺：
//  骨盆 0.98 + 頭心（骨盆上 0.61，短軀幹＋頸根 0.44＋頭心局部 0.17）+ 頭髮頂（頭心上約 0.16）
//  = 1.75，腳底踩在 Y = 0。以成人解剖比例為基準：總高 1.75／頭高（頦—頭頂）約 0.235 = 約 7.5 頭身，
//  肩寬 ±0.225、髖距 ±0.12（雙腳隨髖寬自然分開），並以幾何標誌與表層肌群（鎖骨／胸骨／胸大肌／
//  斜方肌／肩胛／髂嵴／髕骨、股四頭肌／膕繩肌／腓腸肌、肱二頭／三頭肌）與耳鼻軟骨、分開的手指塑形。
//  背部掛黑色書包（主包／翻蓋／前袋／側袋／肩帶，皆為幾何膠囊與橢圓球堆疊，不計入碰撞盒）。

// 各肢段長度（公尺）：大腿 0.45 + 小腿 0.45 + 鞋底，站直時踝高約 0.06、鞋底貼地。
#define SEG_THIGH     0.45f
#define SEG_SHIN      0.45f
#define SEG_UPPER_ARM 0.26f // 上臂縮短
#define SEG_FOREARM   0.23f // 前臂縮短（手臂整體短一點）

static PlayerPalette NormalPalette(void)
{
    PlayerPalette colors;
    colors.skin = (Color){242, 194, 158, 255};    // 自然暖皮膚色
    colors.hair = (Color){24, 14, 8, 255};        // 極深咖啡色頭髮
    colors.shirt = (Color){242, 244, 248, 255};   // 白色短袖T恤
    colors.denim = (Color){96, 116, 152, 255};    // 藍灰飾邊（領口／下襬／袖口）
    colors.pants = (Color){52, 78, 130, 255};     // 藍色牛仔長褲
    colors.shoe = (Color){242, 242, 240, 255};    // 白色運動鞋面
    colors.shoeSole = (Color){158, 158, 156, 255}; // 布鞋底整體灰色
    colors.trim = (Color){42, 32, 26, 255};       // 眼睛與鞋跟提環
    colors.zipper = (Color){185, 190, 195, 255};  // 銀色拉鍊
    colors.backpack = (Color){22, 22, 28, 255};   // 黑色書包
    return colors;
}

// 碰撞閃爍時的紅色調配色，與正常配色交替出現。
static PlayerPalette FlashPalette(void)
{
    PlayerPalette colors;
    colors.skin = (Color){255, 175, 155, 255};
    colors.hair = (Color){45, 32, 24, 255};
    colors.shirt = (Color){255, 130, 120, 255};
    colors.denim = (Color){205, 70, 80, 255};
    colors.pants = (Color){185, 85, 90, 255};
    colors.shoe = (Color){255, 170, 60, 255};
    colors.shoeSole = (Color){255, 205, 185, 255};
    colors.trim = (Color){120, 40, 40, 255};
    colors.zipper = (Color){255, 180, 180, 255};
    colors.backpack = (Color){95, 35, 35, 255};
    return colors;
}

// 手動光影色階：factor > 1 提亮受光面、< 1 壓暗背光與貼合處；RGB 乘倍率並截頂 255。
static Color ShadeColor(Color color, float factor)
{
    Color shaded;
    float r = color.r * factor;
    float g = color.g * factor;
    float b = color.b * factor;
    shaded.r = (unsigned char)(r > 255.0f ? 255.0f : r);
    shaded.g = (unsigned char)(g > 255.0f ? 255.0f : g);
    shaded.b = (unsigned char)(b > 255.0f ? 255.0f : b);
    shaded.a = 255;
    return shaded;
}

// 在目前矩陣空間的中心點畫被拉伸的橢圓球（sx／sy／sz 為各軸倍率），
// 用於橢圓臉型、骨盆與手掌，避免方塊感。
static void DrawScaledSphere(Vector3 center, float radius,
                             float sx, float sy, float sz, Color color)
{
    rlPushMatrix();
    rlTranslatef(center.x, center.y, center.z);
    rlScalef(sx, sy, sz);
    rlTranslatef(-center.x, -center.y, -center.z);
    DrawSphere(center, radius, color);
    rlPopMatrix();
}

// 立體運動鞋（局部座標，前進 -Z，加大版）：白色中底膠囊＋師大紅鞋面膠囊＋白色鞋頭球
// ＋兩條白色橫向鞋帶膠囊＋鞋跟提環，全長約 0.30。呼叫時矩陣已平移到腳踝並套用踝角。
static void DrawShoeLocal(PlayerPalette colors)
{
    float flut = sinf(airTime * 28.0f) * 0.004f; // 空中鞋帶微顫（著地 airTime=0 時為 0）
    DrawCapsule((Vector3){0.0f, -0.008f, 0.055f}, (Vector3){0.0f, -0.014f, -0.17f},
                0.05f, 4, 10, colors.shoeSole);                        // 白色鞋底（加寬）
    DrawCapsule((Vector3){0.0f, 0.012f, 0.05f}, (Vector3){0.0f, 0.006f, -0.16f},
                0.063f, 6, 12, colors.shoe);                           // 紅色鞋面（加寬）
    DrawScaledSphere((Vector3){0.0f, 0.004f, -0.165f}, 0.053f, 1.08f, 0.75f, 1.05f,
                     colors.shoeSole);                                 // 白色鞋頭（加寬）
    DrawCapsule((Vector3){-0.045f, 0.055f + flut, -0.055f}, (Vector3){0.045f, 0.055f + flut, -0.07f},
                0.011f, 3, 8, ShadeColor(colors.shoeSole, 1.05f));      // 鞋帶一（灰色）
    DrawCapsule((Vector3){-0.047f, 0.05f + flut, -0.095f}, (Vector3){0.047f, 0.05f + flut, -0.11f},
                0.011f, 3, 8, ShadeColor(colors.shoeSole, 1.05f));      // 鞋帶二
    DrawCapsule((Vector3){0.0f, 0.024f, 0.06f}, (Vector3){0.0f, 0.074f, 0.082f},
                0.013f, 3, 8, colors.trim);                            // 鞋跟提環
    // 鞋面細節：鞋舌橢圓、新鞋帶兩條、外側白色條紋兩條、鞋跟護片與踝口環。
    DrawScaledSphere((Vector3){0.0f, 0.055f, -0.03f}, 0.035f, 0.9f, 0.6f, 1.2f,
                     ShadeColor(colors.shoe, 1.05f));                   // 鞋舌
    DrawCapsule((Vector3){-0.042f, 0.06f, -0.02f}, (Vector3){0.042f, 0.06f, -0.035f},
                0.011f, 3, 8, ShadeColor(colors.shoeSole, 1.05f));                           // 鞋帶三
    DrawCapsule((Vector3){-0.048f, 0.045f, -0.13f}, (Vector3){0.048f, 0.045f, -0.145f},
                0.011f, 3, 8, ShadeColor(colors.shoeSole, 1.05f));                           // 鞋帶四
    // 鞋帶第二段（每條下方平行一根，模擬交叉編織陰影層，灰階）。
    DrawCapsule((Vector3){-0.045f, 0.042f, -0.055f}, (Vector3){0.045f, 0.042f, -0.07f},
                0.01f, 3, 8, ShadeColor(colors.shoeSole, 0.95f));
    DrawCapsule((Vector3){-0.047f, 0.037f, -0.095f}, (Vector3){0.047f, 0.037f, -0.11f},
                0.01f, 3, 8, ShadeColor(colors.shoeSole, 0.95f));
    DrawCapsule((Vector3){-0.042f, 0.047f, -0.02f}, (Vector3){0.042f, 0.047f, -0.035f},
                0.01f, 3, 8, ShadeColor(colors.shoeSole, 0.95f));
    DrawCapsule((Vector3){-0.048f, 0.032f, -0.13f}, (Vector3){0.048f, 0.032f, -0.145f},
                0.01f, 3, 8, ShadeColor(colors.shoeSole, 0.95f));
    // 鞋帶第三層：四條平行細帶（加深編織層次，灰階）。
    DrawCapsule((Vector3){-0.045f, 0.03f, -0.055f}, (Vector3){0.045f, 0.03f, -0.07f},
                0.009f, 3, 8, ShadeColor(colors.shoeSole, 0.88f));
    DrawCapsule((Vector3){-0.047f, 0.025f, -0.095f}, (Vector3){0.047f, 0.025f, -0.11f},
                0.009f, 3, 8, ShadeColor(colors.shoeSole, 0.88f));
    DrawCapsule((Vector3){-0.042f, 0.035f, -0.02f}, (Vector3){0.042f, 0.035f, -0.035f},
                0.009f, 3, 8, ShadeColor(colors.shoeSole, 0.88f));
    DrawCapsule((Vector3){-0.048f, 0.02f, -0.13f}, (Vector3){0.048f, 0.02f, -0.145f},
                0.009f, 3, 8, ShadeColor(colors.shoeSole, 0.88f));
    DrawCapsule((Vector3){-0.055f, 0.01f, 0.02f}, (Vector3){-0.058f, 0.0f, -0.08f},
                0.012f, 3, 8, colors.denim);                           // 左側條紋（紅褐）
    DrawCapsule((Vector3){0.055f, 0.01f, 0.02f}, (Vector3){0.058f, 0.0f, -0.08f},
                0.012f, 3, 8, colors.denim);                           // 右側條紋（紅褐）
    DrawScaledSphere((Vector3){0.0f, 0.005f, 0.075f}, 0.04f, 1.0f, 0.9f, 0.7f,
                     ShadeColor(colors.shoe, 0.9f));                   // 鞋跟護片
    DrawCylinderEx((Vector3){0.0f, 0.05f, 0.01f}, (Vector3){0.0f, 0.09f, 0.015f},
                   0.052f, 0.05f, 12, ShadeColor(colors.shoe, 0.9f));   // 踝口環
    // 鞋底防滑粒：沿鞋底十二顆小橢圓球（深色鞋底紋在白鞋底上可見）。
    {
        int k;
        int s;
        for (k = 0; k < 24; k++) {
            DrawScaledSphere((Vector3){0.0f, -0.052f, 0.03f - (float)k * 0.0092f}, 0.018f, 1.25f, 0.7f, 1.3f,
                             ShadeColor(colors.shoeSole, 0.92f)); // 防滑粒（灰色布底同色系）
        }
        // 鞋底兩側車縫小球（每側五顆）、紅褐反光片、鞋舌小標兩顆、鞋頭防撞球兩顆。
        for (s = -1; s <= 1; s += 2) {
            for (k = 0; k < 9; k++) {
                DrawSphere((Vector3){(float)s * 0.048f, -0.005f, 0.02f - (float)k * 0.024f}, 0.009f,
                           ShadeColor(colors.shoeSole, 0.8f));
            }
        }
        DrawSphere((Vector3){-0.06f, 0.0f, -0.12f}, 0.014f, colors.denim);
        DrawSphere((Vector3){0.06f, 0.0f, -0.12f}, 0.014f, colors.denim);
        DrawSphere((Vector3){0.0f, 0.075f, -0.04f}, 0.011f, colors.trim);
        DrawSphere((Vector3){0.0f, 0.075f, -0.015f}, 0.011f, colors.trim);
        DrawScaledSphere((Vector3){-0.03f, -0.005f, -0.185f}, 0.028f, 1.0f, 0.8f, 0.8f,
                         ShadeColor(colors.shoeSole, 0.95f));
        DrawScaledSphere((Vector3){0.03f, -0.005f, -0.185f}, 0.028f, 1.0f, 0.8f, 0.8f,
                         ShadeColor(colors.shoeSole, 0.95f));
    }
}

// 階層式腿部（呼叫端已在骨盆矩陣內）：髖平移到 sideX、繞 X 轉 hipDeg 畫大腿膠囊，
// 再平移到膝、繞 X 轉 kneeDeg（負值小腿向後彎）畫小腿，最後到腳踝轉 ankleDeg 畫鞋。
// 每個關節都補一顆球（髖 0.082／膝 0.066／踝 0.05），彎曲時無縫不破洞。
static void DrawLegLocal(float sideX, float hipDeg, float kneeDeg, float ankleDeg,
                         PlayerPalette colors)
{
    rlPushMatrix();
    rlTranslatef(sideX, -0.02f, 0.0f);
    rlRotatef(hipDeg, 1.0f, 0.0f, 0.0f);
    DrawSphere((Vector3){0.0f, 0.0f, 0.0f}, 0.090f, ShadeColor(colors.pants, 0.92f));
    DrawCapsule((Vector3){0.0f, 0.03f, 0.0f}, (Vector3){0.0f, -SEG_THIGH, 0.0f},
                0.085f, 6, 12, colors.pants);                           // 大腿（加粗）
    DrawScaledSphere((Vector3){0.0f, -0.22f, 0.0f}, 0.08f, 1.0f, 1.4f, 1.0f,
                     ShadeColor(colors.pants, 0.98f));                    // 大腿中段過渡球
    DrawCapsule((Vector3){0.0f, -0.02f, 0.0f}, (Vector3){0.0f, -0.10f, 0.0f},
                0.092f, 5, 12, ShadeColor(colors.pants, 0.84f));        // 大腿根布料堆疊
    // 表層肌群：股四頭肌（大腿前側膨出）與膕繩肌（大腿後側），融入褲管輪廓。
    DrawCapsule((Vector3){0.0f, -0.06f, -0.038f}, (Vector3){0.0f, -0.30f, -0.048f},
                0.050f, 5, 10, ShadeColor(colors.pants, 1.06f));
    DrawCapsule((Vector3){0.0f, -0.06f, 0.04f}, (Vector3){0.0f, -0.28f, 0.048f},
                0.045f, 5, 10, ShadeColor(colors.pants, 0.90f));
    // 肌纖維束＋褶皺環（幾何細節）：股四頭肌左右各一束、膕繩肌左右各一束、
    // 大腿三道橫向布料環、股四頭肌腱一條與四道橫向肌紋。
    {
        int k;
        for (k = -1; k <= 1; k += 2) {
            float fx = (float)k * 0.032f;
            DrawCapsule((Vector3){fx, -0.07f, -0.04f}, (Vector3){fx, -0.29f, -0.05f},
                        0.042f, 5, 10, ShadeColor(colors.pants, 1.06f));
            DrawCapsule((Vector3){fx * 0.94f, -0.07f, 0.045f}, (Vector3){fx * 0.94f, -0.27f, 0.05f},
                        0.038f, 5, 10, ShadeColor(colors.pants, 0.90f));
        }
        DrawCylinderEx((Vector3){0.0f, -0.12f, 0.0f}, (Vector3){0.0f, -0.16f, 0.0f},
                       0.088f, 0.089f, 12, ShadeColor(colors.pants, 0.88f));
        DrawCylinderEx((Vector3){0.0f, -0.20f, 0.0f}, (Vector3){0.0f, -0.24f, 0.0f},
                       0.089f, 0.088f, 12, ShadeColor(colors.pants, 0.94f));
        DrawCylinderEx((Vector3){0.0f, -0.28f, 0.0f}, (Vector3){0.0f, -0.32f, 0.0f},
                       0.087f, 0.086f, 12, ShadeColor(colors.pants, 0.88f));
        DrawCapsule((Vector3){0.0f, -0.36f, -0.04f}, (Vector3){0.0f, -0.42f, -0.045f},
                    0.024f, 4, 10, ShadeColor(colors.pants, 1.05f));   // 股四頭肌腱
        for (k = 0; k < 4; k++) {
            float yy = -0.10f - (float)k * 0.06f;
            DrawCapsule((Vector3){-0.04f, yy, -0.085f}, (Vector3){0.04f, yy, -0.085f},
                        0.012f, 3, 8, ShadeColor(colors.pants, 0.92f)); // 股四頭肌紋
        }
    }
    // 大腿追加細節：四道布料環、七道縱向褶×2 段、三排橫向微褶、股四頭／膕繩外側束、外側縫線四段。
    {
        int k;
        int s;
        float outS = sideX < 0.0f ? -1.0f : 1.0f;
        for (k = 0; k < 4; k++) {
            float yy = -0.10f - (float)k * 0.08f;
            DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy - 0.03f, 0.0f},
                           0.089f - (float)k * 0.002f, 0.088f - (float)k * 0.002f, 12,
                           ShadeColor(colors.pants, (k % 2) ? 0.88f : 0.94f));
        }
        for (k = 0; k < 7; k++) {
            float a = (float)k * 0.8975979f;
            float cx = cosf(a);
            float sz = sinf(a);
            DrawCapsule((Vector3){cx * 0.088f, -0.05f, sz * 0.088f}, (Vector3){cx * 0.089f, -0.24f, sz * 0.089f},
                        0.009f, 3, 8, ShadeColor(colors.pants, 0.92f));
            DrawCapsule((Vector3){cx * 0.089f, -0.24f, sz * 0.089f}, (Vector3){cx * 0.088f, -0.40f, sz * 0.088f},
                        0.009f, 3, 8, ShadeColor(colors.pants, 0.92f));
        }
        for (k = 0; k < 3; k++) {
            float yy = -0.12f - (float)k * 0.08f;
            int j;
            for (j = 0; j < 6; j++) {
                float a = (float)j * 1.0471976f;
                float a2 = a + 0.5f;
                DrawCapsule((Vector3){cosf(a) * 0.09f, yy, sinf(a) * 0.09f},
                            (Vector3){cosf(a2) * 0.09f, yy, sinf(a2) * 0.09f},
                            0.008f, 3, 8, ShadeColor(colors.pants, 0.95f));
            }
        }
        for (s = -1; s <= 1; s += 2) {
            float fx = (float)s * 0.045f;
            DrawCapsule((Vector3){fx, -0.07f, -0.042f}, (Vector3){fx, -0.29f, -0.052f},
                        0.04f, 5, 10, ShadeColor(colors.pants, 1.06f));
            DrawCapsule((Vector3){fx * 0.94f, -0.07f, 0.046f}, (Vector3){fx * 0.94f, -0.26f, 0.05f},
                        0.036f, 5, 10, ShadeColor(colors.pants, 0.90f));
        }
        for (k = 0; k < 4; k++) {
            float y0 = -0.06f - (float)k * 0.09f;
            DrawCapsule((Vector3){outS * 0.09f, y0, 0.0f}, (Vector3){outS * 0.09f, y0 - 0.07f, 0.0f},
                        0.007f, 3, 8, ShadeColor(colors.pants, 1.1f));     // 外側縫線
        }
    }
    // 大腿追加：五道布料環、八道縱向褶×2 段（偏移角）、四排橫向微褶。
    {
        int k;
        for (k = 0; k < 5; k++) {
            float yy = -0.08f - (float)k * 0.07f;
            DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy - 0.03f, 0.0f},
                           0.09f - (float)k * 0.001f, 0.089f - (float)k * 0.001f, 12,
                           ShadeColor(colors.pants, (k % 2) ? 0.9f : 0.96f));
        }
        for (k = 0; k < 8; k++) {
            float a = (float)k * 0.7853982f + 0.4f;
            float cx = cosf(a);
            float sz = sinf(a);
            DrawCapsule((Vector3){cx * 0.089f, -0.05f, sz * 0.089f}, (Vector3){cx * 0.09f, -0.24f, sz * 0.09f},
                        0.009f, 3, 8, ShadeColor(colors.pants, 0.92f));
            DrawCapsule((Vector3){cx * 0.09f, -0.24f, sz * 0.09f}, (Vector3){cx * 0.088f, -0.40f, sz * 0.088f},
                        0.009f, 3, 8, ShadeColor(colors.pants, 0.92f));
        }
        for (k = 0; k < 5; k++) {
            float yy = -0.09f - (float)k * 0.06f;
            int j;
            for (j = 0; j < 8; j++) {
                float a = (float)j * 0.7853982f + 0.2f;
                float a2 = a + 0.45f;
                DrawCapsule((Vector3){cosf(a) * 0.091f, yy, sinf(a) * 0.091f},
                            (Vector3){cosf(a2) * 0.091f, yy, sinf(a2) * 0.091f},
                            0.008f, 3, 8, ShadeColor(colors.pants, 0.95f));
            }
        }
    }
    // 大腿側袋：外側一顆短膠囊（幾何細節），左右以 sideX 正負判外側。
    {
        float outX = sideX < 0.0f ? -0.078f : 0.078f;
        DrawCapsule((Vector3){outX, -0.15f, 0.01f}, (Vector3){outX, -0.25f, 0.01f},
                    0.032f, 4, 10, ShadeColor(colors.pants, 0.85f));
        DrawCapsule((Vector3){outX, -0.145f, -0.02f}, (Vector3){outX, -0.145f, 0.04f},
                    0.02f, 4, 10, ShadeColor(colors.pants, 0.8f));       // 側袋蓋
        DrawCapsule((Vector3){outX * 1.08f, -0.16f, 0.01f}, (Vector3){outX * 1.08f, -0.24f, 0.01f},
                    0.01f, 3, 8, ShadeColor(colors.pants, 0.92f));       // 側袋縫線
        DrawScaledSphere((Vector3){outX * 1.15f, -0.19f, 0.035f}, 0.014f, 1.0f, 1.0f, 1.0f,
                         colors.zipper);                                  // 側袋鈕扣
        {
            int k;
            float sx = outX * 1.256f;
            for (k = 0; k < 7; k++) {
                float a = (float)k * 0.8975979f;
                float a2 = a + 0.55f;
                DrawCapsule((Vector3){sx, -0.20f + sinf(a) * 0.045f, 0.01f + cosf(a) * 0.025f},
                            (Vector3){sx, -0.20f + sinf(a2) * 0.045f, 0.01f + cosf(a2) * 0.025f},
                            0.006f, 3, 8, ShadeColor(colors.pants, 1.1f)); // 側袋車縫
            }
        }
    }
    rlTranslatef(0.0f, -SEG_THIGH, 0.0f);
    rlRotatef(kneeDeg, 1.0f, 0.0f, 0.0f);
    DrawSphere((Vector3){0.0f, 0.0f, 0.0f}, 0.072f, ShadeColor(colors.pants, 0.88f));
    // 髕骨（patella）：膝前扁圓小球，膝彎時隨小腿節點轉向但仍貼在關節前方。
    DrawScaledSphere((Vector3){0.0f, 0.0f, -0.052f}, 0.040f, 0.9f, 1.1f, 0.6f,
                     ShadeColor(colors.pants, 1.12f));
    DrawCapsule((Vector3){0.0f, -0.01f, 0.055f}, (Vector3){0.0f, -0.06f, 0.06f},
                0.028f, 4, 10, ShadeColor(colors.pants, 0.75f));          // 膝後窩摺痕
    DrawCapsule((Vector3){0.0f, 0.03f, -0.01f}, (Vector3){0.0f, -0.05f, -0.01f},
                0.06f, 5, 10, ShadeColor(colors.pants, 0.95f));           // 膝關節跨越過渡膠囊
    DrawScaledSphere((Vector3){0.0f, -0.22f, 0.0f}, 0.055f, 1.0f, 1.4f, 1.0f,
                     ShadeColor(colors.pants, 0.98f));                    // 小腿中段過渡球
    DrawScaledSphere((Vector3){0.0f, -SEG_SHIN + 0.02f, -0.03f}, 0.04f, 1.0f, 1.0f, 1.0f,
                     ShadeColor(colors.pants, 1.05f));                    // 踝前過渡球
    DrawCapsule((Vector3){0.0f, 0.01f, -0.045f}, (Vector3){0.0f, -0.06f, -0.05f},
                0.02f, 4, 10, ShadeColor(colors.pants, 1.05f));           // 髕韌帶
    DrawCapsule((Vector3){-0.03f, -0.02f, -0.062f}, (Vector3){0.03f, -0.02f, -0.062f},
                0.009f, 3, 8, ShadeColor(colors.pants, 0.85f));           // 膝前摺痕一
    DrawCapsule((Vector3){-0.028f, -0.045f, -0.058f}, (Vector3){0.028f, -0.045f, -0.058f},
                0.009f, 3, 8, ShadeColor(colors.pants, 0.85f));           // 膝前摺痕二
    DrawCapsule((Vector3){-0.03f, -0.03f, 0.062f}, (Vector3){0.03f, -0.03f, 0.062f},
                0.009f, 3, 8, ShadeColor(colors.pants, 0.8f));            // 膝後摺痕二
    DrawCapsule((Vector3){0.0f, 0.01f, 0.0f}, (Vector3){0.0f, -SEG_SHIN + 0.02f, 0.0f},
                0.062f, 6, 12, ShadeColor(colors.pants, 0.97f));        // 小腿（加粗）
    // 小腿三頭肌（腓腸肌）：小腿後側上段膨出膠囊。
    DrawCapsule((Vector3){0.0f, -0.05f, 0.028f}, (Vector3){0.0f, -0.24f, 0.042f},
                0.042f, 5, 10, ShadeColor(colors.pants, 1.02f));
    // 小腿肌纖維束＋前側脛前肌＋三道腓腸肌紋＋三條前側縫線（幾何細節）。
    {
        int k;
        for (k = -1; k <= 1; k++) {
            float fx = (float)k * 0.026f;
            DrawCapsule((Vector3){fx, -0.06f, 0.03f}, (Vector3){fx, -0.23f, 0.044f},
                        0.034f, 4, 10, ShadeColor(colors.pants, 1.02f));  // 腓腸肌分束
        }
        for (k = -1; k <= 1; k += 2) {
            float fx = (float)k * 0.025f;
            DrawCapsule((Vector3){fx, -0.06f, -0.04f}, (Vector3){fx, -0.30f, -0.045f},
                        0.03f, 4, 10, ShadeColor(colors.pants, 1.04f));   // 脛前肌束
        }
        for (k = 0; k < 3; k++) {
            float yy = -0.08f - (float)k * 0.06f;
            float fx = ((float)k - 1.0f) * 0.03f;
            DrawCapsule((Vector3){-0.035f, yy, 0.068f}, (Vector3){0.035f, yy, 0.068f},
                        0.01f, 3, 8, ShadeColor(colors.pants, 0.9f));     // 腓腸肌紋
            DrawCapsule((Vector3){fx, yy, -0.055f}, (Vector3){fx, yy - 0.18f, -0.055f},
                        0.01f, 3, 8, ShadeColor(colors.pants, 0.9f));     // 前側縫線
        }
    }
    DrawCylinderEx((Vector3){0.0f, -SEG_SHIN + 0.10f, 0.0f},
                   (Vector3){0.0f, -SEG_SHIN + 0.03f, 0.0f},
                   0.068f, 0.066f, 12, ShadeColor(colors.pants, 0.85f)); // 褲腳收口
    DrawCylinderEx((Vector3){0.0f, -0.16f, 0.0f}, (Vector3){0.0f, -0.20f, 0.0f},
                   0.064f, 0.063f, 12, ShadeColor(colors.pants, 0.88f)); // 小腿布料環一
    DrawCylinderEx((Vector3){0.0f, -0.28f, 0.0f}, (Vector3){0.0f, -0.32f, 0.0f},
                   0.063f, 0.062f, 12, ShadeColor(colors.pants, 0.94f)); // 小腿布料環二
    DrawCapsule((Vector3){0.0f, -SEG_SHIN + 0.06f, 0.0f}, (Vector3){0.0f, -SEG_SHIN, 0.0f},
                0.054f, 5, 10, ShadeColor(colors.shoeSole, 0.95f));      // 襪口
    // 小腿追加細節：腓腸／脛前外側束、三道布料環、兩道襪環、八道縱向褶、三排橫向微褶、
    // 褲腳羅紋八條、外側縫線四段。
    {
        int k;
        int s;
        float outS = sideX < 0.0f ? -1.0f : 1.0f;
        for (s = -1; s <= 1; s += 2) {
            float fx = (float)s * 0.04f;
            DrawCapsule((Vector3){fx, -0.06f, 0.032f}, (Vector3){fx, -0.22f, 0.046f},
                        0.032f, 4, 10, ShadeColor(colors.pants, 1.02f));
            DrawCapsule((Vector3){fx, -0.06f, -0.042f}, (Vector3){fx, -0.29f, -0.047f},
                        0.028f, 4, 10, ShadeColor(colors.pants, 1.04f));
        }
        for (k = 0; k < 3; k++) {
            float yy = -0.10f - (float)k * 0.12f;
            DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy - 0.03f, 0.0f},
                           0.057f, 0.056f, 12, ShadeColor(colors.pants, (k % 2) ? 0.88f : 0.94f));
        }
        DrawCylinderEx((Vector3){0.0f, -SEG_SHIN + 0.012f, 0.0f}, (Vector3){0.0f, -SEG_SHIN + 0.032f, 0.0f},
                       0.056f, 0.055f, 12, ShadeColor(colors.shoeSole, 0.95f)); // 襪環一
        DrawCylinderEx((Vector3){0.0f, -SEG_SHIN + 0.04f, 0.0f}, (Vector3){0.0f, -SEG_SHIN + 0.055f, 0.0f},
                       0.055f, 0.054f, 12, ShadeColor(colors.shoeSole, 0.95f)); // 襪環二
        for (k = 0; k < 8; k++) {
            float a = (float)k * 0.7853982f;
            DrawCapsule((Vector3){cosf(a) * 0.064f, -0.06f, sinf(a) * 0.064f},
                        (Vector3){cosf(a) * 0.064f, -0.34f, sinf(a) * 0.064f},
                        0.008f, 3, 8, ShadeColor(colors.pants, 0.92f));
        }
        for (k = 0; k < 3; k++) {
            float yy = -0.14f - (float)k * 0.10f;
            int j;
            for (j = 0; j < 4; j++) {
                float a = (float)j * 1.5707963f;
                float a2 = a + 0.6f;
                DrawCapsule((Vector3){cosf(a) * 0.065f, yy, sinf(a) * 0.065f},
                            (Vector3){cosf(a2) * 0.065f, yy, sinf(a2) * 0.065f},
                            0.008f, 3, 8, ShadeColor(colors.pants, 0.95f));
            }
        }
        for (k = 0; k < 16; k++) {
            float a = (float)k * 0.3926991f;
            DrawCapsule((Vector3){cosf(a) * 0.066f, -SEG_SHIN + 0.015f, sinf(a) * 0.066f},
                        (Vector3){cosf(a) * 0.066f, -SEG_SHIN + 0.055f, sinf(a) * 0.066f},
                        0.007f, 3, 8, ShadeColor(colors.shoeSole, 0.95f)); // 褲腳羅紋（16 條）
        }
        for (k = 0; k < 4; k++) {
            float y0 = -0.06f - (float)k * 0.09f;
            DrawCapsule((Vector3){outS * 0.064f, y0, 0.0f}, (Vector3){outS * 0.064f, y0 - 0.07f, 0.0f},
                        0.007f, 3, 8, ShadeColor(colors.pants, 1.1f));     // 小腿外側縫線
        }
        // 小腿追加：四道布料環、八道縱向褶、三排橫向微褶。
        for (k = 0; k < 4; k++) {
            float yy = -0.09f - (float)k * 0.09f;
            DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy - 0.03f, 0.0f},
                           0.058f, 0.057f, 12, ShadeColor(colors.pants, (k % 2) ? 0.9f : 0.96f));
        }
        for (k = 0; k < 8; k++) {
            float a = (float)k * 0.7853982f + 0.4f;
            DrawCapsule((Vector3){cosf(a) * 0.065f, -0.06f, sinf(a) * 0.065f},
                        (Vector3){cosf(a) * 0.065f, -0.34f, sinf(a) * 0.065f},
                        0.008f, 3, 8, ShadeColor(colors.pants, 0.92f));
        }
        for (k = 0; k < 3; k++) {
            float yy = -0.13f - (float)k * 0.09f;
            int j;
            for (j = 0; j < 8; j++) {
                float a = (float)j * 0.7853982f + 0.2f;
                float a2 = a + 0.45f;
                DrawCapsule((Vector3){cosf(a) * 0.066f, yy, sinf(a) * 0.066f},
                            (Vector3){cosf(a2) * 0.066f, yy, sinf(a2) * 0.066f},
                            0.008f, 3, 8, ShadeColor(colors.pants, 0.95f));
            }
        }
    }
    rlTranslatef(0.0f, -SEG_SHIN, 0.0f);
    rlRotatef(ankleDeg, 1.0f, 0.0f, 0.0f);
    DrawSphere((Vector3){0.0f, 0.0f, 0.0f}, 0.058f, ShadeColor(colors.pants, 0.90f));
    DrawShoeLocal(colors);
    rlPopMatrix();
}

// 階層式手臂（呼叫端已在胸腔矩陣內）：肩平移到 sideX、繞 Z 外展後繞 X 前擺畫上臂（丹寧袖），
// 再平移到肘、繞 X 彎肘畫前臂（丹寧袖＋白色袖口），手腕處是皮膚色橢圓手掌＋微微張開的四指與拇指膠囊。
static void DrawArmLocal(float sideX, float sideSign, float shoulderDeg, float outwardDeg,
                         float elbowDeg, PlayerPalette colors)
{
    rlPushMatrix();
    rlTranslatef(sideX, 0.355f, 0.0f); // 肩關節略降低，避免聳肩感
    rlRotatef(sideSign * outwardDeg, 0.0f, 0.0f, 1.0f);
    rlRotatef(shoulderDeg, 1.0f, 0.0f, 0.0f);
    DrawSphere((Vector3){0.0f, 0.0f, 0.0f}, 0.06f, colors.shirt); // 肩峰（長袖袖帽、略縮小）
    // 長袖設計：白色袖套全包上臂至肘，袖面縫線環為同色系細節（簡化撞色）。
    DrawCapsule((Vector3){0.0f, 0.02f, 0.0f}, (Vector3){0.0f, -SEG_UPPER_ARM, 0.0f},
                0.058f, 6, 12, colors.shirt);          // 長袖袖套（白色、細臂）
    DrawCapsule((Vector3){0.0f, -0.105f, 0.0f}, (Vector3){0.0f, -0.135f, 0.0f},
                0.06f, 5, 10, colors.shirt);           // 袖面縫線環（同色系）
    // 表層肌群：肱二頭肌（前側膨出膠囊）與肱三頭肌（後側膠囊），同為袖內白色系。
    DrawCapsule((Vector3){0.0f, -0.05f, -0.032f}, (Vector3){0.0f, -0.21f, -0.042f},
                0.031f, 5, 10, colors.shirt);
    DrawCapsule((Vector3){0.0f, -0.05f, 0.036f}, (Vector3){0.0f, -0.21f, 0.042f},
                0.029f, 5, 10, colors.shirt);
    DrawScaledSphere((Vector3){0.0f, -0.14f, 0.0f}, 0.052f, 1.0f, 1.3f, 1.0f,
                     colors.shirt);                     // 上臂中段過渡球（袖身飽滿銜接）
    // 肌纖維與袖褶細節：三角肌前／上／後三顆分束球、肱二頭與三頭肌左右分束、
    // 上臂兩道布料環、第二條白色條紋環與三道肱二頭肌紋。
    DrawScaledSphere((Vector3){0.0f, 0.03f, -0.045f}, 0.04f, 1.0f, 0.9f, 1.0f, ShadeColor(colors.shirt, 1.08f));
    DrawScaledSphere((Vector3){0.0f, 0.05f, 0.02f}, 0.045f, 1.0f, 0.9f, 1.0f, colors.shirt);
    DrawScaledSphere((Vector3){0.0f, 0.025f, 0.05f}, 0.045f, 1.0f, 0.9f, 1.0f, colors.shirt);
    {
        int k;
        for (k = -1; k <= 1; k += 2) {
            float fx = (float)k * 0.028f;
            DrawCapsule((Vector3){fx, -0.06f, -0.035f}, (Vector3){fx, -0.20f, -0.045f},
                        0.027f, 4, 10, colors.shirt);
            DrawCapsule((Vector3){fx, -0.06f, 0.038f}, (Vector3){fx, -0.20f, 0.044f},
                        0.022f, 4, 10, colors.shirt);
        }
        DrawCylinderEx((Vector3){0.0f, -0.12f, 0.0f}, (Vector3){0.0f, -0.16f, 0.0f},
                       0.058f, 0.057f, 12, colors.shirt); // 袖套下緣環
        DrawCylinderEx((Vector3){0.0f, -0.19f, 0.0f}, (Vector3){0.0f, -0.23f, 0.0f},
                       0.057f, 0.056f, 12, colors.shirt); // 袖身肌束環
        DrawCapsule((Vector3){0.0f, -0.095f, 0.0f}, (Vector3){0.0f, -0.125f, 0.0f},
                    0.059f, 5, 10, ShadeColor(colors.denim, 0.9f));      // 第二條飾邊環
        for (k = 0; k < 3; k++) {
            float yy = -0.08f - (float)k * 0.05f;
            DrawCapsule((Vector3){-0.03f, yy, -0.065f}, (Vector3){0.03f, yy, -0.065f},
                        0.01f, 3, 8, colors.shirt);     // 肱二頭肌紋
        }
    }
    // 袖子追加細節：三角肌環形分束球 6、外側肌束、中央肱二頭束、四道袖褶環、
    // 六道縱向袖褶×2 段、兩排橫向微褶、兩道條紋車縫環（每環八段）、肩部縫線四段。
    {
        int k;
        int s;
        for (k = 0; k < 6; k++) {
            float a = (float)k * 1.0471976f;
            DrawScaledSphere((Vector3){cosf(a) * 0.044f, 0.045f, sinf(a) * 0.044f}, 0.028f, 1.0f, 0.9f, 1.0f,
                             colors.shirt);
        }
        for (s = -1; s <= 1; s += 2) {
            float fx = (float)s * 0.04f;
            DrawCapsule((Vector3){fx, -0.06f, -0.038f}, (Vector3){fx, -0.20f, -0.048f},
                        0.022f, 4, 10, colors.shirt);
            DrawCapsule((Vector3){fx, -0.06f, 0.042f}, (Vector3){fx, -0.20f, 0.048f},
                        0.024f, 4, 10, colors.shirt);
        }
        DrawCapsule((Vector3){0.0f, -0.06f, -0.055f}, (Vector3){0.0f, -0.20f, -0.06f},
                    0.022f, 4, 10, colors.shirt);
        for (k = 0; k < 4; k++) {
            float yy = -0.07f - (float)k * 0.05f;
            DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy - 0.02f, 0.0f},
                           0.058f, 0.057f, 12, ShadeColor(colors.shirt, (k % 2) ? 0.92f : 0.97f));
        }
        for (k = 0; k < 6; k++) {
            float a = (float)k * 1.0471976f;
            float cx = cosf(a);
            float sz = sinf(a);
            DrawCapsule((Vector3){cx * 0.056f, -0.04f, sz * 0.064f}, (Vector3){cx * 0.058f, -0.16f, sz * 0.066f},
                        0.009f, 3, 8, colors.shirt);
            DrawCapsule((Vector3){cx * 0.058f, -0.16f, sz * 0.066f}, (Vector3){cx * 0.056f, -0.26f, sz * 0.064f},
                        0.009f, 3, 8, colors.shirt);
        }
        for (k = 0; k < 2; k++) {
            float yy = k == 0 ? -0.10f : -0.19f;
            int j;
            for (j = 0; j < 6; j++) {
                float a = (float)j * 1.0471976f;
                float a2 = a + 0.5f;
                DrawCapsule((Vector3){cosf(a) * 0.06f, yy, sinf(a) * 0.06f},
                            (Vector3){cosf(a2) * 0.068f, yy, sinf(a2) * 0.068f},
                            0.008f, 3, 8, colors.shirt);
            }
        }
        for (k = 0; k < 2; k++) {
            float yy = k == 0 ? -0.065f : -0.11f;
            int j;
            for (j = 0; j < 8; j++) {
                float a = (float)j * 0.7853982f;
                float a2 = a + 0.45f;
                DrawCapsule((Vector3){cosf(a) * 0.064f, yy, sinf(a) * 0.064f},
                            (Vector3){cosf(a2) * 0.072f, yy, sinf(a2) * 0.072f},
                            0.006f, 3, 8, ShadeColor(colors.denim, 1.1f));
            }
        }
        for (k = 0; k < 4; k++) {
            float a = (float)k * 1.5707963f + 0.4f;
            DrawCapsule((Vector3){cosf(a) * 0.062f, 0.02f, sinf(a) * 0.062f},
                        (Vector3){cosf(a) * 0.06f, -0.03f, sinf(a) * 0.06f},
                        0.009f, 3, 8, ShadeColor(colors.denim, 0.85f));    // 三角肌下緣縫線
        }
    }
    // 上臂追加：六道袖褶環、八道縱向袖褶×2 段、四排橫向微褶、第三道條紋車縫環、三角肌縫線環。
    {
        int k;
        for (k = 0; k < 6; k++) {
            float yy = -0.06f - (float)k * 0.032f;
            DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy - 0.02f, 0.0f},
                           0.067f - (float)k * 0.001f, 0.066f - (float)k * 0.001f, 12,
                           ShadeColor(colors.shirt, 0.94f));
        }
        for (k = 0; k < 8; k++) {
            float a = (float)k * 0.7853982f + 0.4f;
            float cx = cosf(a);
            float sz = sinf(a);
            DrawCapsule((Vector3){cx * 0.058f, -0.04f, sz * 0.066f}, (Vector3){cx * 0.067f, -0.16f, sz * 0.067f},
                        0.009f, 3, 8, colors.shirt);
            DrawCapsule((Vector3){cx * 0.067f, -0.16f, sz * 0.067f}, (Vector3){cx * 0.065f, -0.26f, sz * 0.065f},
                        0.009f, 3, 8, colors.shirt);
        }
        for (k = 0; k < 6; k++) {
            float yy = -0.07f - (float)k * 0.03f;
            int j;
            for (j = 0; j < 8; j++) {
                float a = (float)j * 0.7853982f + 0.2f;
                float a2 = a + 0.45f;
                DrawCapsule((Vector3){cosf(a) * 0.069f, yy, sinf(a) * 0.069f},
                            (Vector3){cosf(a2) * 0.069f, yy, sinf(a2) * 0.069f},
                            0.008f, 3, 8, ShadeColor(colors.shirt, 0.92f));
            }
        }
        for (k = 0; k < 8; k++) {
            float a = (float)k * 0.7853982f;
            float a2 = a + 0.45f;
            DrawCapsule((Vector3){cosf(a) * 0.074f, -0.145f, sinf(a) * 0.074f},
                        (Vector3){cosf(a2) * 0.074f, -0.145f, sinf(a2) * 0.074f},
                        0.006f, 3, 8, ShadeColor(colors.denim, 1.1f));    // 第三道條紋車縫環
            DrawCapsule((Vector3){cosf(a) * 0.064f, 0.0f, sinf(a) * 0.064f},
                        (Vector3){cosf(a2) * 0.072f, 0.0f, sinf(a2) * 0.072f},
                        0.007f, 3, 8, ShadeColor(colors.denim, 0.9f));     // 三角肌縫線環
        }
    }
    rlTranslatef(0.0f, -SEG_UPPER_ARM, 0.0f);
    rlRotatef(elbowDeg, 1.0f, 0.0f, 0.0f);
    DrawSphere((Vector3){0.0f, 0.0f, 0.0f}, 0.052f, colors.shirt); // 肘關節球（袖內）
    DrawCapsule((Vector3){0.0f, 0.01f, -0.05f}, (Vector3){0.0f, -0.01f, -0.058f},
                0.018f, 3, 8, colors.shirt);            // 肘窩摺痕（袖面）
    DrawScaledSphere((Vector3){0.0f, 0.0f, -0.02f}, 0.04f, 1.0f, 0.9f, 0.8f,
                     colors.shirt);                      // 肘前覆蓋球（袖內）
    DrawCapsule((Vector3){0.0f, 0.025f, -0.048f}, (Vector3){0.0f, 0.005f, -0.056f},
                0.016f, 3, 8, colors.shirt);            // 肘窩第二摺痕
    DrawCapsule((Vector3){0.0f, 0.01f, 0.0f}, (Vector3){0.0f, -SEG_FOREARM, 0.0f},
                0.049f, 6, 12, colors.shirt);          // 前臂（白色長袖、細臂）
    DrawCylinderEx((Vector3){0.0f, -SEG_FOREARM + 0.015f, 0.0f}, (Vector3){0.0f, -SEG_FOREARM - 0.005f, 0.0f},
                   0.054f, 0.052f, 12, ShadeColor(colors.denim, 0.95f));   // 腕口飾邊環（藍灰）
    DrawScaledSphere((Vector3){0.0f, -0.05f, 0.0f}, 0.05f, 1.0f, 1.1f, 1.0f,
                     colors.shirt);                     // 肘下過渡球（袖內）
    DrawScaledSphere((Vector3){0.0f, -0.13f, 0.0f}, 0.052f, 1.0f, 1.35f, 1.0f,
                     colors.shirt);                     // 前臂中段過渡球（袖內）
    DrawCapsule((Vector3){0.0f, -SEG_FOREARM + 0.05f, 0.0f}, (Vector3){0.0f, -SEG_FOREARM, 0.0f},
                0.056f, 5, 10, ShadeColor(colors.shirt, 1.0f));          // 白色袖口邊
    // 前臂伸肌分束：沿前臂背側三條平行膠囊（幾何細節）。
    {
        int k;
        for (k = -1; k <= 1; k++) {
            float fx = (float)k * 0.024f;
            DrawCapsule((Vector3){fx, -0.04f, 0.02f}, (Vector3){fx, -0.18f, 0.032f},
                        0.022f, 4, 10, colors.shirt);
        }
        // 前臂追加：外側伸肌分束兩條、前臂兩道褶皺環、袖口羅紋八條、腕部摺痕一條、縱向袖褶四條。
        for (k = -1; k <= 1; k += 2) {
            float fx = (float)k * 0.04f;
            DrawCapsule((Vector3){fx, -0.05f, 0.025f}, (Vector3){fx, -0.17f, 0.038f},
                        0.022f, 4, 10, colors.shirt);
            float a = (float)((k + 1) / 2) * 1.5707963f;
            DrawCapsule((Vector3){cosf(a) * 0.052f, -0.05f, sinf(a) * 0.052f},
                        (Vector3){cosf(a) * 0.052f, -0.20f, sinf(a) * 0.052f},
                        0.008f, 3, 8, colors.shirt);
        }
        DrawCylinderEx((Vector3){0.0f, -0.08f, 0.0f}, (Vector3){0.0f, -0.11f, 0.0f},
                       0.052f, 0.051f, 12, colors.shirt);
        DrawCylinderEx((Vector3){0.0f, -0.15f, 0.0f}, (Vector3){0.0f, -0.18f, 0.0f},
                       0.051f, 0.05f, 12, colors.shirt);
        for (k = 0; k < 16; k++) {
            float a = (float)k * 0.3926991f;
            DrawCapsule((Vector3){cosf(a) * 0.058f, -SEG_FOREARM + 0.01f, sinf(a) * 0.066f},
                        (Vector3){cosf(a) * 0.058f, -SEG_FOREARM + 0.05f, sinf(a) * 0.066f},
                        0.007f, 3, 8, colors.shirt);    // 袖口羅紋（16 條）
        }
        DrawCapsule((Vector3){0.0f, -SEG_FOREARM + 0.005f, -0.04f}, (Vector3){0.0f, -SEG_FOREARM - 0.015f, -0.045f},
                    0.012f, 3, 8, colors.shirt);         // 腕部摺痕（袖口同色）
        for (k = 0; k < 4; k++) {
            float a = (float)k * 1.5707963f + 0.4f;
            DrawCapsule((Vector3){cosf(a) * 0.052f, -0.04f, sinf(a) * 0.052f},
                        (Vector3){cosf(a) * 0.05f, -0.19f, sinf(a) * 0.05f},
                        0.008f, 3, 8, colors.shirt);    // 前臂縱向肌束線
        }
        // 前臂追加：三道褶皺環、六道縱向肌束線、三排橫向微褶。
        for (k = 0; k < 3; k++) {
            float yy = -0.06f - (float)k * 0.06f;
            DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy - 0.025f, 0.0f},
                           0.052f, 0.051f, 12, colors.shirt);
        }
        for (k = 0; k < 6; k++) {
            float a = (float)k * 1.0471976f + 0.3f;
            DrawCapsule((Vector3){cosf(a) * 0.061f, -0.04f, sinf(a) * 0.061f},
                        (Vector3){cosf(a) * 0.059f, -0.20f, sinf(a) * 0.059f},
                        0.008f, 3, 8, colors.shirt);
        }
        for (k = 0; k < 3; k++) {
            float yy = -0.07f - (float)k * 0.055f;
            int j;
            for (j = 0; j < 6; j++) {
                float a = (float)j * 1.0471976f + 0.2f;
                float a2 = a + 0.45f;
                DrawCapsule((Vector3){cosf(a) * 0.054f, yy, sinf(a) * 0.054f},
                            (Vector3){cosf(a2) * 0.062f, yy, sinf(a2) * 0.062f},
                            0.008f, 3, 8, colors.shirt);
            }
        }
    }
    DrawScaledSphere((Vector3){0.0f, -SEG_FOREARM - 0.055f, 0.0f}, 0.065f, 0.88f, 1.08f, 0.88f,
                     ShadeColor(colors.skin, 1.05f));                    // 手掌（縮短）
    DrawScaledSphere((Vector3){0.0f, -SEG_FOREARM - 0.03f, 0.03f}, 0.03f, 1.0f, 0.9f, 0.9f,
                     colors.shirt);                    // 掌根球（袖口同色，無透膚）
    DrawScaledSphere((Vector3){-sideSign * 0.035f, -SEG_FOREARM - 0.07f, -0.03f}, 0.032f, 1.0f, 1.0f, 0.9f,
                     ShadeColor(colors.skin, 0.97f));                    // 拇指丘
    DrawScaledSphere((Vector3){sideSign * 0.035f, -SEG_FOREARM - 0.075f, -0.025f}, 0.028f, 1.0f, 1.0f, 0.9f,
                     ShadeColor(colors.skin, 0.97f));                    // 小指丘
    DrawScaledSphere((Vector3){0.0f, -SEG_FOREARM - 0.11f, -0.035f}, 0.03f, 1.1f, 0.8f, 0.7f,
                     ShadeColor(colors.skin, 0.97f));                    // 指丘
    // 分開的手指：四指由掌心下緣微微張開前伸（避免融合），每指分兩節並加指節球與指甲；
    // 拇指在內前側斜出兩節＋指甲；另加掌紋兩條、手背肌腱三條與腕部肌腱兩條。
    // 指尖依前臂軸向延續並微前彎，奔跑擺臂時自然可見。
    {
        int fi;
        int k;
        for (fi = 0; fi < 4; fi++) {
            float fx = ((float)fi - 1.5f) * 0.026f;
            Vector3 base = {fx * 0.55f, -SEG_FOREARM - 0.095f, -0.012f};
            Vector3 mid = {fx * 0.85f, -SEG_FOREARM - 0.13f, -0.022f};
            Vector3 tip = {fx, -SEG_FOREARM - 0.15f, -0.032f};
            DrawCapsule(base, mid, 0.009f, 3, 8, ShadeColor(colors.skin, 0.98f));
            DrawCapsule(mid, tip, 0.008f, 3, 8, ShadeColor(colors.skin, 0.98f));
            DrawCapsule(tip, (Vector3){fx * 1.05f, -SEG_FOREARM - 0.168f, -0.04f},
                        0.0075f, 3, 8, ShadeColor(colors.skin, 0.98f));     // 第三指節
            DrawCapsule((Vector3){fx * 1.05f, -SEG_FOREARM - 0.168f, -0.04f},
                        (Vector3){fx * 1.1f, -SEG_FOREARM - 0.182f, -0.046f},
                        0.0065f, 3, 8, ShadeColor(colors.skin, 0.98f));     // 第四指節（手指縮短）
            DrawSphere((Vector3){fx * 0.85f, -SEG_FOREARM - 0.125f, -0.028f}, 0.016f,
                       ShadeColor(colors.skin, 1.0f));                    // 第二指節球
            DrawCapsule((Vector3){fx, -SEG_FOREARM - 0.12f, -0.03f},
                        (Vector3){fx + 0.013f, -SEG_FOREARM - 0.145f, -0.035f},
                        0.008f, 3, 8, ShadeColor(colors.skin, 0.95f));     // 指蹼側線
            DrawSphere((Vector3){fx * 0.55f, -SEG_FOREARM - 0.10f, -0.02f}, 0.02f,
                       ShadeColor(colors.skin, 1.0f));                    // 指節球
            DrawScaledSphere((Vector3){fx, -SEG_FOREARM - 0.143f, -0.045f}, 0.011f, 1.0f, 0.7f, 0.5f,
                             ShadeColor(colors.skin, 1.25f));             // 指甲
        }
        DrawCapsule((Vector3){-sideSign * 0.048f, -SEG_FOREARM - 0.045f, -0.018f},
                    (Vector3){-sideSign * 0.055f, -SEG_FOREARM - 0.075f, -0.032f},
                    0.011f, 3, 8, ShadeColor(colors.skin, 0.98f));        // 拇指第一節
        DrawCapsule((Vector3){-sideSign * 0.055f, -SEG_FOREARM - 0.075f, -0.032f},
                    (Vector3){-sideSign * 0.062f, -SEG_FOREARM - 0.10f, -0.042f},
                    0.010f, 3, 8, ShadeColor(colors.skin, 0.98f));        // 拇指第二節
        DrawScaledSphere((Vector3){-sideSign * 0.06f, -SEG_FOREARM - 0.095f, -0.05f}, 0.011f, 1.0f, 0.7f, 0.5f,
                         ShadeColor(colors.skin, 1.25f));                 // 拇指指甲
        DrawCapsule((Vector3){-sideSign * 0.062f, -SEG_FOREARM - 0.10f, -0.042f},
                    (Vector3){-sideSign * 0.066f, -SEG_FOREARM - 0.118f, -0.048f},
                    0.009f, 3, 8, ShadeColor(colors.skin, 0.98f));        // 拇指第三節
        DrawSphere((Vector3){-sideSign * 0.055f, -SEG_FOREARM - 0.08f, -0.035f}, 0.018f,
                   ShadeColor(colors.skin, 1.0f));                        // 拇指指節球
        DrawCapsule((Vector3){-0.03f, -SEG_FOREARM - 0.09f, -0.055f}, (Vector3){0.03f, -SEG_FOREARM - 0.11f, -0.055f},
                    0.008f, 3, 8, ShadeColor(colors.skin, 0.85f));        // 掌紋一
        DrawCapsule((Vector3){-0.025f, -SEG_FOREARM - 0.11f, -0.05f}, (Vector3){0.025f, -SEG_FOREARM - 0.125f, -0.05f},
                    0.008f, 3, 8, ShadeColor(colors.skin, 0.85f));        // 掌紋二
        for (k = -1; k <= 1; k++) {
            float fx = (float)k * 0.03f;
            DrawCapsule((Vector3){fx, -SEG_FOREARM - 0.07f, -0.045f}, (Vector3){fx, -SEG_FOREARM - 0.12f, -0.05f},
                        0.009f, 3, 8, colors.shirt);     // 手背肌腱
        }
        for (k = -1; k <= 1; k += 2) {
            float fx = (float)k * 0.02f;
            DrawCapsule((Vector3){fx, -SEG_FOREARM + 0.02f, -0.03f}, (Vector3){fx, -SEG_FOREARM - 0.03f, -0.035f},
                        0.01f, 3, 8, colors.shirt);       // 腕部肌腱（袖口同色）
        }
        for (k = 0; k < 4; k++) {
            float fx = -0.045f + (float)k * 0.03f;
            DrawCapsule((Vector3){fx, -SEG_FOREARM - 0.03f, -0.05f}, (Vector3){fx * 1.1f, -SEG_FOREARM - 0.085f, -0.058f},
                        0.006f, 3, 8, ShadeColor(colors.skin, 0.85f));     // 手背靜脈
        }
        for (k = 0; k < 8; k++) {
            float xx = -0.05f + (float)k * 0.0143f;
            DrawCapsule((Vector3){xx, -SEG_FOREARM - 0.085f, -0.058f}, (Vector3){xx + 0.012f, -SEG_FOREARM - 0.085f, -0.058f},
                        0.006f, 3, 8, ShadeColor(colors.skin, 0.88f));     // 掌背車縫
        }
    }
    rlPopMatrix();
}

// 頭部（呼叫端已在頸部節點矩陣內，原點為頸根）：膚色脖子短圓柱＋橢圓臉型＋多層次立體短髮
//（後腦弧度、兩側鬢角、前額微蓬瀏海），讓背影與側面一看就是年輕大學生；
// 後腦髮尾帶次級飄動（隨步伐相位與垂直速度延遲）。頭心在局部 (0, 0.17, 0)：
// 解剖比例（7.5 頭身鏈長）：總高 1.75／頭高（頦—頭頂）約 0.233，臉球縱徑約 0.235，
// 附軟骨結構的鼻子（鼻樑＋鼻翼基底）與耳朵（耳廓球＋耳前軟骨小球）。
static void DrawHeadLocal(PlayerPalette colors)
{
    Vector3 center = {0.0f, 0.19f, 0.0f}; // 頭心上移 0.02 讓脖子更明顯（頦下至領口約 5.8 公分）
    float bounceY = -ClampFloat(verticalVelocity * 0.003f, -0.035f, 0.035f)
                    + 0.012f * sinf(runCycle * 2.0f - 1.1f);
    bounceY *= 0.75f + currentRunSpeed / 20.0f; // 髮尾擺動隨速度加大（次級運動，不影響關節角）
    if (airTime > 0.0f) {
        bounceY += sinf(airTime * 20.0f) * 0.002f; // 空中髮絲微顫
    }
    float trailZ = ClampFloat(verticalVelocity * 0.002f, -0.02f, 0.03f);
    int i;
    DrawCylinderEx((Vector3){0.0f, -0.05f, 0.0f}, (Vector3){0.0f, 0.10f, 0.0f},
                   0.06f, 0.056f, 12, ShadeColor(colors.skin, 0.80f));   // 脖子（拉長顯露）
    DrawScaledSphere(center, 0.112f, 0.90f, 1.05f, 0.96f,
                     ShadeColor(colors.skin, 0.95f));                    // 橢圓臉型（7.5 頭身頭高）
    DrawScaledSphere((Vector3){center.x, center.y - 0.064f, center.z - 0.01f}, 0.088f,
                     0.85f, 0.9f, 0.92f, ShadeColor(colors.skin, 0.88f)); // 下巴收分
    // 頭髮兩層明暗：下層暗棕（後腦弧度）、上層受光深棕提亮，錯位做出蓬鬆髮流。
    DrawScaledSphere((Vector3){center.x, center.y + 0.03f, center.z + 0.024f}, 0.118f,
                     0.98f, 0.94f, 1.0f, ShadeColor(colors.hair, 0.82f)); // 短髮主體（略收緊）
    DrawScaledSphere((Vector3){center.x, center.y + 0.05f, center.z - 0.038f}, 0.102f,
                     1.0f, 0.82f, 1.0f, ShadeColor(colors.hair, 1.28f));
    // 瀏海（短髮版）：主排 15 束＋上排 11 束短膠囊，長度較舊版縮短約一半，束距更細。
    for (i = -10; i <= 10; i++) {
        Vector3 start = {center.x + (float)i * 0.0095f, center.y + 0.088f, center.z - 0.082f};
        Vector3 end = {center.x + (float)i * 0.010f, center.y + 0.075f, center.z - 0.10f};
        DrawCapsule(start, end, 0.016f, 3, 8, ShadeColor(colors.hair, 0.95f));
    }
    for (i = -7; i <= 7; i++) {
        Vector3 start = {center.x + (float)i * 0.0125f, center.y + 0.102f, center.z - 0.062f};
        Vector3 end = {center.x + (float)i * 0.0135f, center.y + 0.09f, center.z - 0.08f};
        DrawCapsule(start, end, 0.014f, 3, 8, ShadeColor(colors.hair, 1.05f));
    }
    // 瀏海第三排：13 束更短的貼額細束（幾何細節）。
    for (i = -8; i <= 8; i++) {
        Vector3 start = {center.x + (float)i * 0.012f, center.y + 0.098f, center.z - 0.072f};
        Vector3 end = {center.x + (float)i * 0.013f, center.y + 0.088f, center.z - 0.09f};
        DrawCapsule(start, end, 0.012f, 3, 8, ShadeColor(colors.hair, 0.9f));
    }
    // 兩側鬢角：每側三束平行短膠囊往下收，銜接耳朵上方；同側再疊三顆太陽穴髮層橢圓球。
    {
        int s;
        int j;
        for (s = -1; s <= 1; s += 2) {
            for (j = 0; j < 3; j++) {
                float sx = (float)s * (0.092f + (float)j * 0.007f);
                DrawCapsule((Vector3){sx, center.y + 0.048f - (float)j * 0.004f, center.z + 0.008f},
                            (Vector3){sx * 1.05f, center.y - 0.02f, center.z + 0.01f},
                            0.018f, 3, 8, ShadeColor(colors.hair, 0.85f));
                DrawScaledSphere((Vector3){(float)s * (0.085f + (float)j * 0.008f),
                                           center.y + 0.05f - (float)j * 0.03f, center.z + 0.02f},
                                 0.028f, 0.8f, 1.0f, 0.9f, ShadeColor(colors.hair, 0.88f));
            }
        }
    }
    // 後腦勺分層髮尾（短髮版）：主排 21 束（末端由 -0.075 縮短至 -0.042）＋上排 15 束，帶次級飄動。
    for (i = -14; i <= 14; i++) {
        Vector3 start = {center.x + (float)i * 0.0062f, center.y + 0.006f, center.z + 0.092f};
        Vector3 end = {center.x + (float)i * 0.007f + bounceY * 0.3f,
                       center.y - 0.025f + bounceY, center.z + 0.112f + trailZ};
        DrawCapsule(start, end, 0.016f, 3, 8, ShadeColor(colors.hair, 0.72f));
    }
    for (i = -10; i <= 10; i++) {
        Vector3 start = {center.x + (float)i * 0.0085f, center.y + 0.028f, center.z + 0.088f};
        Vector3 end = {center.x + (float)i * 0.0095f, center.y - 0.002f, center.z + 0.108f};
        DrawCapsule(start, end, 0.014f, 3, 8, ShadeColor(colors.hair, 0.82f));
    }
    // 後髮第三排：17 束最短的貼頸細束（幾何細節）。
    for (i = -11; i <= 11; i++) {
        Vector3 start = {center.x + (float)i * 0.007f, center.y + 0.012f, center.z + 0.096f};
        Vector3 end = {center.x + (float)i * 0.0078f, center.y - 0.01f, center.z + 0.112f};
        DrawCapsule(start, end, 0.012f, 3, 8, ShadeColor(colors.hair, 0.78f));
    }
    // 頭頂髮流細節：九條由前額髮際往後上方梳起的短膠囊（縮短版）＋十三條高光細流＋
    // 十顆頭頂小髮球＋頸後一層貼合的髮尾橢圓（銜接後腦至脖子，避免髮際硬切）。
    for (i = -6; i <= 6; i++) {
        Vector3 start = {center.x + (float)i * 0.016f, center.y + 0.068f, center.z - 0.05f};
        Vector3 end = {center.x + (float)i * 0.014f, center.y + 0.088f, center.z + 0.015f};
        DrawCapsule(start, end, 0.010f, 3, 8, ShadeColor(colors.hair, 1.15f));
    }
    for (i = -9; i <= 9; i++) {
        Vector3 start = {center.x + (float)i * 0.0105f, center.y + 0.092f, center.z - 0.055f};
        Vector3 end = {center.x + (float)i * 0.0115f, center.y + 0.10f, center.z - 0.005f};
        DrawCapsule(start, end, 0.008f, 3, 8, ShadeColor(colors.hair, 1.3f));
    }
    for (i = 0; i < 18; i++) {
        float a = (float)i * 0.3490659f;
        DrawScaledSphere((Vector3){center.x + cosf(a) * 0.06f, center.y + 0.082f,
                                   center.z + sinf(a) * 0.052f},
                         0.02f, 1.0f, 0.7f, 1.0f, ShadeColor(colors.hair, (i % 2) ? 1.1f : 0.9f));
    }
    for (i = -7; i <= 7; i++) {
        Vector3 start = {center.x + (float)i * 0.0115f, center.y - 0.04f, center.z + 0.082f};
        Vector3 end = {center.x + (float)i * 0.0125f, center.y - 0.048f, center.z + 0.098f};
        DrawCapsule(start, end, 0.013f, 3, 8, ShadeColor(colors.hair, 0.75f));
    }
    DrawScaledSphere((Vector3){center.x, center.y - 0.058f, center.z + 0.072f}, 0.09f,
                     1.05f, 0.8f, 0.7f, ShadeColor(colors.hair, 0.78f)); // 頸後髮層
    // 頭頂第二圈小髮球（12）＋頭頂微束網格（5 列×6 排短弧膠囊）：增加髮絲密度。
    for (i = 0; i < 20; i++) {
        float a = (float)i * 0.3141593f + 0.16f;
        DrawScaledSphere((Vector3){center.x + cosf(a) * 0.055f, center.y + 0.095f,
                                   center.z + sinf(a) * 0.042f},
                         0.016f, 1.0f, 0.7f, 1.0f, ShadeColor(colors.hair, (i % 2) ? 0.95f : 1.15f));
    }
    {
        int ix;
        int iz;
        for (ix = -3; ix <= 3; ix++) {
            for (iz = 0; iz < 16; iz++) {
                float yy = center.y + 0.102f - fabsf((float)iz - 7.5f) * 0.0015f;
                Vector3 start = {center.x + (float)ix * 0.016f, yy, center.z - 0.055f + (float)iz * 0.0075f};
                Vector3 end = {start.x + 0.008f, yy + 0.008f, start.z + 0.012f};
                DrawCapsule(start, end, 0.007f, 3, 8, ShadeColor(colors.hair, 1.2f));
            }
        }
    }
    // 後腦殼層迴圈：18 個角度×2 排短弧束貼合後腦曲面＋頂部弧束 18 條（增加短髮密度）。
    {
        int j;
        for (i = 0; i < 30; i++) {
            float a = 3.14159265f * 0.5f + (float)i * 0.1047198f; // 由左側經後腦到右側
            float cx = cosf(a);
            float sz = sinf(a);
            DrawCapsule((Vector3){center.x + cx * 0.105f, center.y + 0.045f, center.z + sz * 0.10f},
                        (Vector3){center.x + cx * 0.108f, center.y + 0.005f, center.z + sz * 0.112f},
                        0.011f, 3, 8, ShadeColor(colors.hair, 0.8f));
            DrawCapsule((Vector3){center.x + cx * 0.10f, center.y + 0.07f, center.z + sz * 0.095f},
                        (Vector3){center.x + cx * 0.104f, center.y + 0.038f, center.z + sz * 0.106f},
                        0.010f, 3, 8, ShadeColor(colors.hair, 0.9f));
        }
        for (j = 0; j < 18; j++) {
            float a = (float)j * 0.3490659f;
            Vector3 start = {center.x + cosf(a) * 0.085f, center.y + 0.075f, center.z + sinf(a) * 0.065f};
            Vector3 end = {center.x + cosf(a) * 0.09f, center.y + 0.10f, center.z + sinf(a) * 0.07f};
            DrawCapsule(start, end, 0.009f, 3, 8, ShadeColor(colors.hair, 1.15f));
        }
    }
    // 兩側髮流（每側六束由鬢角往後上方梳）＋太陽穴第二列髮層球＋外側第二排鬢角束。
    {
        int s;
        int j;
        for (s = -1; s <= 1; s += 2) {
            for (j = 0; j < 10; j++) {
                Vector3 start = {(float)s * (0.088f + (float)j * 0.004f),
                                 center.y + 0.045f - (float)j * 0.012f, center.z - 0.02f + (float)j * 0.008f};
                Vector3 end = {(float)s * (0.082f + (float)j * 0.004f),
                               center.y + 0.075f - (float)j * 0.012f, center.z + 0.03f + (float)j * 0.008f};
                DrawCapsule(start, end, 0.011f, 3, 8, ShadeColor(colors.hair, 1.05f));
            }
            for (j = 0; j < 5; j++) {
                DrawScaledSphere((Vector3){(float)s * (0.075f + (float)j * 0.006f),
                                           center.y + 0.075f - (float)j * 0.024f, center.z + 0.025f},
                                 0.026f, 0.8f, 1.0f, 0.9f, ShadeColor(colors.hair, 0.92f));
            }
            for (j = 0; j < 4; j++) {
                float sx = (float)s * (0.105f + (float)j * 0.006f);
                DrawCapsule((Vector3){sx, center.y + 0.04f, center.z + 0.012f},
                            (Vector3){sx * 1.03f, center.y - 0.028f, center.z + 0.014f},
                            0.016f, 3, 8, ShadeColor(colors.hair, 0.82f));
            }
        }
        // 頸後第二排短束（9 束，位於第一排下方）。
        for (j = -7; j <= 7; j++) {
            Vector3 start = {center.x + (float)j * 0.0115f, center.y - 0.048f, center.z + 0.088f};
            Vector3 end = {center.x + (float)j * 0.0125f, center.y - 0.055f, center.z + 0.102f};
            DrawCapsule(start, end, 0.011f, 3, 8, ShadeColor(colors.hair, 0.72f));
        }
    }
    // 耳朵（耳廓球＋耳前軟骨小球）、軟骨鼻子（鼻樑＋鼻翼基底）與眼睛。
    DrawSphere((Vector3){-0.104f, center.y - 0.01f, center.z}, 0.028f,
               ShadeColor(colors.skin, 0.95f));
    DrawSphere((Vector3){0.104f, center.y - 0.01f, center.z}, 0.028f,
               ShadeColor(colors.skin, 0.95f));
    DrawScaledSphere((Vector3){-0.098f, center.y - 0.008f, center.z - 0.014f}, 0.018f,
                     0.7f, 1.0f, 0.9f, ShadeColor(colors.skin, 0.9f));
    DrawScaledSphere((Vector3){0.098f, center.y - 0.008f, center.z - 0.014f}, 0.018f,
                     0.7f, 1.0f, 0.9f, ShadeColor(colors.skin, 0.9f));
    DrawScaledSphere((Vector3){center.x, center.y - 0.026f, center.z - 0.104f}, 0.022f,
                     0.8f, 1.15f, 0.9f, ShadeColor(colors.skin, 0.92f));   // 鼻樑軟骨
    DrawScaledSphere((Vector3){center.x, center.y - 0.046f, center.z - 0.098f}, 0.016f,
                     1.25f, 0.7f, 0.8f, ShadeColor(colors.skin, 0.88f));   // 鼻翼基底
    DrawSphere((Vector3){-0.044f, center.y + 0.008f, center.z - 0.10f}, 0.012f, colors.trim);
    DrawSphere((Vector3){0.044f, center.y + 0.008f, center.z - 0.10f}, 0.012f, colors.trim);
    // 臉部與頸部細節：內耳小球＋耳廓緣膠囊、上下眼瞼、眉毛、鼻孔、臉頰與胸鎖乳突肌膠囊。
    DrawSphere((Vector3){-0.10f, center.y - 0.01f, center.z - 0.01f}, 0.016f, ShadeColor(colors.skin, 0.88f));
    DrawSphere((Vector3){0.10f, center.y - 0.01f, center.z - 0.01f}, 0.016f, ShadeColor(colors.skin, 0.88f));
    DrawCapsule((Vector3){-0.104f, center.y + 0.012f, center.z}, (Vector3){-0.102f, center.y - 0.02f, center.z - 0.01f},
                0.008f, 3, 8, ShadeColor(colors.skin, 0.85f));
    DrawCapsule((Vector3){0.104f, center.y + 0.012f, center.z}, (Vector3){0.102f, center.y - 0.02f, center.z - 0.01f},
                0.008f, 3, 8, ShadeColor(colors.skin, 0.85f));
    DrawCapsule((Vector3){-0.065f, center.y + 0.035f, center.z - 0.102f}, (Vector3){-0.02f, center.y + 0.038f, center.z - 0.106f},
                0.008f, 3, 8, colors.trim);                                 // 眉毛
    DrawCapsule((Vector3){0.02f, center.y + 0.038f, center.z - 0.106f}, (Vector3){0.065f, center.y + 0.035f, center.z - 0.102f},
                0.008f, 3, 8, colors.trim);
    DrawScaledSphere((Vector3){-0.044f, center.y + 0.012f, center.z - 0.098f}, 0.016f, 1.0f, 0.6f, 0.5f,
                     ShadeColor(colors.skin, 0.9f));                       // 眼瞼
    DrawScaledSphere((Vector3){0.044f, center.y + 0.012f, center.z - 0.098f}, 0.016f, 1.0f, 0.6f, 0.5f,
                     ShadeColor(colors.skin, 0.9f));
    DrawSphere((Vector3){-0.012f, center.y - 0.05f, center.z - 0.105f}, 0.007f, ShadeColor(colors.skin, 0.7f)); // 鼻孔
    DrawSphere((Vector3){0.012f, center.y - 0.05f, center.z - 0.105f}, 0.007f, ShadeColor(colors.skin, 0.7f));
    DrawScaledSphere((Vector3){-0.055f, center.y - 0.035f, center.z - 0.085f}, 0.03f, 1.0f, 0.8f, 0.6f,
                     ShadeColor(colors.skin, 0.97f));                      // 臉頰
    DrawScaledSphere((Vector3){0.055f, center.y - 0.035f, center.z - 0.085f}, 0.03f, 1.0f, 0.8f, 0.6f,
                     ShadeColor(colors.skin, 0.97f));
    DrawCapsule((Vector3){-0.03f, -0.03f, -0.025f}, (Vector3){-0.045f, 0.055f, -0.01f},
                0.014f, 3, 8, ShadeColor(colors.skin, 0.85f));             // 胸鎖乳突肌
    DrawCapsule((Vector3){0.03f, -0.03f, -0.025f}, (Vector3){0.045f, 0.055f, -0.01f},
                0.014f, 3, 8, ShadeColor(colors.skin, 0.85f));
    // 臉部末段細節：睫毛（每眼三根細膠囊）、第二圈耳廓緣、嘴巴一線、鼻翼、頸環兩道、下顎線兩條。
    {
        int s;
        int j;
        for (s = -1; s <= 1; s += 2) {
            for (j = 0; j < 5; j++) {
                float ex = (float)s * (0.032f + (float)j * 0.012f);
                DrawCapsule((Vector3){ex, center.y + 0.018f, center.z - 0.104f},
                            (Vector3){ex * 1.08f, center.y + 0.024f, center.z - 0.11f},
                            0.005f, 3, 8, colors.trim);                   // 睫毛
            }
            DrawCapsule((Vector3){(float)s * 0.098f, center.y + 0.006f, center.z - 0.006f},
                        (Vector3){(float)s * 0.096f, center.y - 0.014f, center.z - 0.016f},
                        0.007f, 3, 8, ShadeColor(colors.skin, 0.82f));     // 耳廓第二圈緣
            DrawCapsule((Vector3){(float)s * 0.096f, center.y - 0.014f, center.z - 0.016f},
                        (Vector3){(float)s * 0.098f, center.y - 0.026f, center.z - 0.006f},
                        0.007f, 3, 8, ShadeColor(colors.skin, 0.82f));
            DrawSphere((Vector3){(float)s * 0.02f, center.y - 0.048f, center.z - 0.102f}, 0.009f,
                       ShadeColor(colors.skin, 0.85f));                   // 鼻翼
            DrawCapsule((Vector3){(float)s * 0.055f, center.y - 0.055f, center.z - 0.07f},
                        (Vector3){(float)s * 0.02f, center.y - 0.085f, center.z - 0.045f},
                        0.009f, 3, 8, ShadeColor(colors.skin, 0.9f));      // 下顎線
        }
        DrawCapsule((Vector3){-0.018f, center.y - 0.072f, center.z - 0.095f},
                    (Vector3){0.018f, center.y - 0.072f, center.z - 0.095f},
                    0.006f, 3, 8, ShadeColor(colors.skin, 0.75f));         // 嘴巴
        DrawCylinderEx((Vector3){0.0f, -0.015f, 0.0f}, (Vector3){0.0f, 0.005f, 0.0f},
                       0.064f, 0.062f, 12, ShadeColor(colors.skin, 0.85f)); // 頸環一
        DrawCylinderEx((Vector3){0.0f, 0.025f, 0.0f}, (Vector3){0.0f, 0.045f, 0.0f},
                       0.062f, 0.06f, 12, ShadeColor(colors.skin, 0.85f));  // 頸環二
    }
}

// 黑色書包（胸腔子節點、背側 +Z）：主包橢圓囊＋頂部翻蓋＋中央扣帶＋背側前袋
//（附拉鍊線）＋兩側小袋＋越過肩頭的肩帶，全部以橢圓球與膠囊幾何計算堆疊。
// 背包不計入 PlayerBounds：碰撞深度仍只包身體核心（PLAYER_COLLISION_DEPTH），避免提前勾到箱子。
static void DrawBackpackLocal(PlayerPalette colors)
{
    // 主包：垂直橢圓囊（包覆背部中段，頂部約在肩線、前緣貼住軀幹背側）
    DrawScaledSphere((Vector3){0.0f, 0.22f, 0.205f}, 0.175f, 1.02f, 1.32f, 0.60f,
                     ShadeColor(colors.backpack, 0.92f));
    // 頂部翻蓋：上緣較亮的短囊，做出蓋片厚度，只到肩線不遮頭
    DrawScaledSphere((Vector3){0.0f, 0.395f, 0.195f}, 0.125f, 1.22f, 0.55f, 0.62f,
                     ShadeColor(colors.backpack, 1.35f));
    // 翻蓋中央扣帶：短膠囊（壓暗凹陷層）
    DrawCapsule((Vector3){0.0f, 0.37f, 0.265f}, (Vector3){0.0f, 0.28f, 0.275f},
                0.022f, 4, 8, ShadeColor(colors.backpack, 0.65f));
    // 背側前袋：外凸中袋＋銀色拉鍊線
    DrawScaledSphere((Vector3){0.0f, 0.155f, 0.28f}, 0.115f, 1.12f, 1.18f, 0.50f,
                     ShadeColor(colors.backpack, 0.78f));
    DrawCapsule((Vector3){-0.07f, 0.25f, 0.335f}, (Vector3){0.07f, 0.25f, 0.335f},
                0.010f, 3, 8, colors.zipper);
    // 拉鍊齒：主隔層上緣弧形 16 顆、前袋橫線 16 顆、雙側袋上緣各 6 顆，銀色小球沿線排列。
    {
        int k;
        int s;
        for (k = 0; k < 72; k++) {
            float xx = -0.14f + (float)k * 0.0040f;
            DrawSphere((Vector3){xx, 0.345f, 0.265f - fabsf(xx) * 0.22f}, 0.009f, colors.zipper);
        }
        for (k = 0; k < 33; k++) {
            DrawSphere((Vector3){-0.07f + (float)k * 0.0044f, 0.25f, 0.338f}, 0.008f, colors.zipper);
        }
        for (s = -1; s <= 1; s += 2) {
            for (k = 0; k < 14; k++) {
                DrawSphere((Vector3){(float)s * 0.175f, 0.20f, 0.205f + ((float)k - 6.5f) * 0.007f},
                           0.008f, colors.zipper);
            }
        }
        DrawCapsule((Vector3){0.145f, 0.345f, 0.26f}, (Vector3){0.155f, 0.32f, 0.265f},
                    0.01f, 3, 8, colors.zipper);                          // 主拉鍊頭
        DrawCapsule((Vector3){0.0f, 0.25f, 0.34f}, (Vector3){0.0f, 0.225f, 0.345f},
                    0.01f, 3, 8, colors.zipper);                          // 前袋拉鍊頭
        DrawSphere((Vector3){0.0f, 0.215f, 0.345f}, 0.012f, colors.zipper); // 拉環
    }
    // 兩側小袋：主包兩側各一顆直立橢圓囊
    DrawScaledSphere((Vector3){-0.175f, 0.14f, 0.205f}, 0.058f, 1.0f, 1.25f, 0.85f,
                     ShadeColor(colors.backpack, 0.82f));
    DrawScaledSphere((Vector3){0.175f, 0.14f, 0.205f}, 0.058f, 1.0f, 1.25f, 0.85f,
                     ShadeColor(colors.backpack, 0.82f));
    // 肩帶：由肩頂後方包覆到前胸下方的寬膠囊帶（兩側各一，跟隨胸腔矩陣）
    DrawCapsule((Vector3){-0.14f, 0.40f, 0.12f}, (Vector3){-0.155f, 0.34f, -0.07f},
                0.030f, 4, 10, ShadeColor(colors.backpack, 1.1f));
    DrawCapsule((Vector3){0.14f, 0.40f, 0.12f}, (Vector3){0.155f, 0.34f, -0.07f},
                0.030f, 4, 10, ShadeColor(colors.backpack, 1.1f));
    // 背包車縫與織帶細節：前袋橢圓車縫十段、翻蓋邊車縫八段、兩側袋橫帶、
    // 底部兩條壓縮織帶、翻蓋扣帶側襻兩條與頂部提把一條（純視覺，不影響位移）。
    {
        int k;
        for (k = 0; k < 30; k++) {
            float a = (float)k * 0.2094395f;
            float a2 = a + 0.16f;
            DrawCapsule((Vector3){cosf(a) * 0.105f, 0.155f + sinf(a) * 0.11f, 0.338f},
                        (Vector3){cosf(a2) * 0.105f, 0.155f + sinf(a2) * 0.11f, 0.338f},
                        0.007f, 3, 8, ShadeColor(colors.backpack, 1.25f)); // 前袋車縫
        }
        for (k = 0; k < 28; k++) {
            float a = (float)k * 0.2243995f;
            float a2 = a + 0.18f;
            DrawCapsule((Vector3){cosf(a) * 0.135f, 0.395f + sinf(a) * 0.055f, 0.273f},
                        (Vector3){cosf(a2) * 0.135f, 0.395f + sinf(a2) * 0.055f, 0.273f},
                        0.007f, 3, 8, ShadeColor(colors.backpack, 1.25f)); // 翻蓋車縫
        }
        DrawCapsule((Vector3){-0.22f, 0.175f, 0.245f}, (Vector3){-0.13f, 0.175f, 0.245f},
                    0.012f, 3, 8, ShadeColor(colors.backpack, 0.7f));     // 左側袋橫帶
        DrawCapsule((Vector3){0.13f, 0.175f, 0.245f}, (Vector3){0.22f, 0.175f, 0.245f},
                    0.012f, 3, 8, ShadeColor(colors.backpack, 0.7f));     // 右側袋橫帶
        DrawCapsule((Vector3){-0.13f, 0.08f, 0.24f}, (Vector3){0.13f, 0.08f, 0.24f},
                    0.012f, 3, 8, ShadeColor(colors.backpack, 0.7f));     // 底部織帶一
        DrawCapsule((Vector3){-0.135f, 0.12f, 0.245f}, (Vector3){0.135f, 0.12f, 0.245f},
                    0.012f, 3, 8, ShadeColor(colors.backpack, 0.7f));     // 底部織帶二
        DrawCapsule((Vector3){-0.035f, 0.36f, 0.29f}, (Vector3){-0.035f, 0.30f, 0.295f},
                    0.013f, 3, 8, ShadeColor(colors.backpack, 0.55f));    // 扣帶左襻
        DrawCapsule((Vector3){0.035f, 0.36f, 0.29f}, (Vector3){0.035f, 0.30f, 0.295f},
                    0.013f, 3, 8, ShadeColor(colors.backpack, 0.55f));    // 扣帶右襻
        DrawCapsule((Vector3){-0.05f, 0.47f, 0.20f}, (Vector3){0.05f, 0.47f, 0.20f},
                    0.016f, 4, 10, ShadeColor(colors.backpack, 0.75f));   // 頂部提把
        // 主包縱向車縫（每側六段）、右側水壺（瓶身／瓶肩／瓶頸／瓶蓋紋／標籤／高光／固定帶／扣環）、
        // 織帶扣具四件與前袋上方廠徽（純視覺配件，掛在右側袋口）。
        {
            int s;
            int j;
            for (s = -1; s <= 1; s += 2) {
                for (j = 0; j < 14; j++) {
                    float yy = 0.06f + (float)j * 0.026f;
                    DrawCapsule((Vector3){(float)s * 0.09f, yy, 0.292f - (float)j * 0.001f},
                                (Vector3){(float)s * 0.09f, yy + 0.022f, 0.29f - (float)j * 0.001f},
                                0.006f, 3, 8, ShadeColor(colors.backpack, 1.25f));
                }
            }
            DrawCylinderEx((Vector3){0.175f, 0.10f, 0.205f}, (Vector3){0.175f, 0.30f, 0.205f},
                           0.038f, 0.04f, 12, (Color){110, 125, 140, 255}); // 水壺瓶身
            DrawScaledSphere((Vector3){0.175f, 0.315f, 0.205f}, 0.038f, 1.0f, 0.7f, 1.0f,
                             (Color){110, 125, 140, 255});                  // 瓶肩
            DrawCylinderEx((Vector3){0.175f, 0.325f, 0.205f}, (Vector3){0.175f, 0.345f, 0.205f},
                           0.018f, 0.02f, 10, (Color){110, 125, 140, 255}); // 瓶頸
            DrawCylinderEx((Vector3){0.175f, 0.345f, 0.205f}, (Vector3){0.175f, 0.375f, 0.205f},
                           0.022f, 0.022f, 12, colors.trim);               // 瓶蓋
            DrawCylinderEx((Vector3){0.175f, 0.17f, 0.205f}, (Vector3){0.175f, 0.23f, 0.205f},
                           0.041f, 0.041f, 12, colors.shoeSole);           // 標籤帶
            DrawScaledSphere((Vector3){0.175f, 0.10f, 0.205f}, 0.038f, 1.0f, 0.6f, 1.0f,
                             ShadeColor((Color){110, 125, 140, 255}, 0.9f)); // 瓶底
            for (j = 0; j < 12; j++) {
                float a = (float)j * 0.5235988f;
                DrawCapsule((Vector3){0.175f + cosf(a) * 0.023f, 0.348f, 0.205f + sinf(a) * 0.023f},
                            (Vector3){0.175f + cosf(a) * 0.023f, 0.372f, 0.205f + sinf(a) * 0.023f},
                            0.005f, 3, 8, ShadeColor(colors.trim, 1.3f));  // 瓶蓋直紋
            }
            DrawCapsule((Vector3){0.155f, 0.20f, 0.243f}, (Vector3){0.195f, 0.20f, 0.243f},
                        0.007f, 3, 8, colors.denim);                        // 標籤藍灰stripe
            DrawCapsule((Vector3){0.16f, 0.14f, 0.235f}, (Vector3){0.16f, 0.26f, 0.24f},
                        0.007f, 3, 8, ShadeColor(colors.shoeSole, 1.1f));  // 瓶身高光
            DrawCapsule((Vector3){0.155f, 0.12f, 0.245f}, (Vector3){0.155f, 0.28f, 0.245f},
                        0.012f, 3, 8, ShadeColor(colors.backpack, 0.7f));  // 固定帶左
            DrawCapsule((Vector3){0.195f, 0.12f, 0.245f}, (Vector3){0.195f, 0.28f, 0.245f},
                        0.012f, 3, 8, ShadeColor(colors.backpack, 0.7f));  // 固定帶右
            DrawSphere((Vector3){0.175f, 0.285f, 0.245f}, 0.014f, colors.zipper); // 水壺扣環
            DrawScaledSphere((Vector3){-0.135f, 0.10f, 0.245f}, 0.018f, 1.0f, 1.0f, 0.7f, colors.zipper);
            DrawScaledSphere((Vector3){0.135f, 0.10f, 0.245f}, 0.018f, 1.0f, 1.0f, 0.7f, colors.zipper);
            DrawCapsule((Vector3){-0.13f, 0.10f, 0.248f}, (Vector3){-0.13f, 0.13f, 0.248f},
                        0.01f, 3, 8, colors.zipper);
            DrawCapsule((Vector3){0.13f, 0.10f, 0.248f}, (Vector3){0.13f, 0.13f, 0.248f},
                        0.01f, 3, 8, colors.zipper);
            DrawScaledSphere((Vector3){0.0f, 0.28f, 0.30f}, 0.03f, 1.2f, 0.8f, 0.4f, ShadeColor(colors.backpack, 1.5f)); // 廠徽底（灰黑）
            DrawCapsule((Vector3){-0.02f, 0.27f, 0.313f}, (Vector3){0.02f, 0.27f, 0.313f},
                        0.006f, 3, 8, colors.shoeSole);
            DrawCapsule((Vector3){-0.02f, 0.28f, 0.313f}, (Vector3){0.02f, 0.28f, 0.313f},
                        0.006f, 3, 8, colors.shoeSole);
            DrawCapsule((Vector3){-0.02f, 0.29f, 0.313f}, (Vector3){0.02f, 0.29f, 0.313f},
                        0.006f, 3, 8, colors.shoeSole);
        }
        // 包身皺褶 24 條（前表面縱向軟褶）＋底部雙織帶車縫（每帶八段）。
        {
            int j;
            for (j = 0; j < 24; j++) {
                float a = -1.2f + (float)j * 0.1043478f;
                float xx = sinf(a) * 0.16f;
                float zz = 0.31f - fabsf(xx) * 0.35f;
                DrawCapsule((Vector3){xx, 0.10f, zz}, (Vector3){xx, 0.34f, zz - 0.01f},
                            0.008f, 3, 8, ShadeColor(colors.backpack, 0.8f));
            }
            for (j = 0; j < 8; j++) {
                float xx = -0.13f + (float)j * 0.0371f;
                DrawCapsule((Vector3){xx, 0.08f, 0.25f}, (Vector3){xx + 0.03f, 0.08f, 0.25f},
                            0.006f, 3, 8, ShadeColor(colors.backpack, 1.25f));
                DrawCapsule((Vector3){xx, 0.12f, 0.255f}, (Vector3){xx + 0.03f, 0.12f, 0.255f},
                            0.006f, 3, 8, ShadeColor(colors.backpack, 1.25f));
            }
        }
    }
}

// 胸腔階層（呼叫端已在骨盆矩陣內）：繞骨盆先偏航、再俯仰、再側傾；
// 上寬下收的倒三角軀幹以 Z 向縮放 0.78 的橢圓圓柱堆疊（微暖白外套），
// 頂部丹寧肩線、丹寧立領、銀色拉鍊；肩／肘／手與頸／頭皆為其子節點。
static void DrawTorsoAndHead(const PlayerRigPose *pose)
{
    PlayerPalette colors = pose->colors;
    rlPushMatrix();
    rlRotatef(pose->torsoYawDeg, 0.0f, 1.0f, 0.0f);
    rlRotatef(pose->torsoPitchDeg, 1.0f, 0.0f, 0.0f);
    rlRotatef(pose->torsoRollDeg, 0.0f, 0.0f, 1.0f);
    // 橢圓軀幹（只縮放深度 Z）：收腰 -> 胸膛 -> 肩線，色階交替模擬布料波浪。
    rlPushMatrix();
    rlScalef(1.0f, 1.0f, 0.78f);
    // 短軀幹四層堆疊（0.02->0.42）＋兩道布料褶皺環；圍度較舊版收細約 12%，頂層收成斜肩
    //（0.180->0.158 由肩峰斜降至頸根），避免肩頭平台聳肩感。
    DrawCylinderEx((Vector3){0.0f, 0.02f, 0.0f}, (Vector3){0.0f, 0.13f, 0.0f},
                   0.150f, 0.156f, 16, ShadeColor(colors.shirt, 0.94f));
    DrawCylinderEx((Vector3){0.0f, 0.13f, 0.0f}, (Vector3){0.0f, 0.24f, 0.0f},
                   0.156f, 0.170f, 16, ShadeColor(colors.shirt, 1.03f));
    DrawCylinderEx((Vector3){0.0f, 0.24f, 0.0f}, (Vector3){0.0f, 0.34f, 0.0f},
                   0.170f, 0.180f, 16, colors.shirt);
    DrawCylinderEx((Vector3){0.0f, 0.34f, 0.0f}, (Vector3){0.0f, 0.42f, 0.0f},
                   0.180f, 0.158f, 16, colors.shirt);
    DrawCylinderEx((Vector3){0.0f, 0.06f, 0.0f}, (Vector3){0.0f, 0.115f, 0.0f},
                   0.158f, 0.160f, 16, ShadeColor(colors.denim, 0.85f)); // 腰帶邊
    DrawCylinderEx((Vector3){0.0f, 0.115f, 0.0f}, (Vector3){0.0f, 0.14f, 0.0f},
                   0.162f, 0.166f, 16, colors.shirt); // 下襬褶皺環
    DrawCylinderEx((Vector3){0.0f, 0.26f, 0.0f}, (Vector3){0.0f, 0.285f, 0.0f},
                   0.176f, 0.180f, 16, ShadeColor(colors.shirt, 0.90f)); // 胸口褶皺環
    DrawCylinderEx((Vector3){0.0f, 0.345f, 0.0f}, (Vector3){0.0f, 0.42f, 0.0f},
                   0.178f, 0.158f, 16, ShadeColor(colors.denim, 1.0f));  // 肩線（斜肩、略縮）
    rlPopMatrix();
    // 解剖骨標誌與表層肌群（胸腔局部座標，前 -Z、背 +Z）：
    // 胸骨（中央直線）＋左右鎖骨（斜向膠囊）＋胸大肌（前胸雙橢圓膨出）為前側標誌；
    // 斜方肌（頸後橫橢圓）＋肩胛骨尖端（背包兩側露出的扁橢圓）為背側標誌。
    DrawCapsule((Vector3){0.0f, 0.36f, -0.135f}, (Vector3){0.0f, 0.19f, -0.126f},
                0.016f, 4, 10, ShadeColor(colors.denim, 0.80f));          // 胸骨
    DrawCapsule((Vector3){-0.015f, 0.375f, -0.132f}, (Vector3){-0.145f, 0.355f, -0.075f},
                0.015f, 4, 10, ShadeColor(colors.denim, 0.85f));          // 左鎖骨
    DrawCapsule((Vector3){0.015f, 0.375f, -0.132f}, (Vector3){0.145f, 0.355f, -0.075f},
                0.015f, 4, 10, ShadeColor(colors.denim, 0.85f));          // 右鎖骨
    DrawScaledSphere((Vector3){-0.088f, 0.285f, -0.108f}, 0.082f, 1.12f, 0.72f, 0.45f,
                     colors.shirt);                   // 左胸大肌
    DrawScaledSphere((Vector3){0.088f, 0.285f, -0.108f}, 0.082f, 1.12f, 0.72f, 0.45f,
                     colors.shirt);                   // 右胸大肌
    DrawScaledSphere((Vector3){0.0f, 0.40f, 0.055f}, 0.105f, 1.4f, 0.40f, 0.6f,
                     ShadeColor(colors.denim, 0.92f));                   // 斜方肌（壓平降高去聳肩）
    DrawScaledSphere((Vector3){-0.165f, 0.27f, 0.10f}, 0.078f, 0.75f, 1.05f, 0.4f,
                     ShadeColor(colors.shirt, 0.90f));                   // 左肩胛尖端
    // 關節銜接過渡：腰部交界橢圓（骨盆↔軀幹扭轉時不露縫）、頸肩交界橢圓、左右肩窩過渡球。
    DrawScaledSphere((Vector3){0.0f, 0.02f, 0.0f}, 0.16f, 0.95f, 0.7f, 0.8f,
                     colors.shirt);                    // 腰部過渡（配合窄骨盆）
    DrawScaledSphere((Vector3){0.0f, 0.44f, 0.0f}, 0.085f, 1.3f, 0.7f, 0.9f,
                     colors.shirt);                       // 頸肩交界（袖色，避免肩頭透膚）
    DrawScaledSphere((Vector3){-0.195f, 0.355f, 0.0f}, 0.068f, 1.1f, 0.9f, 0.9f,
                     colors.shirt);                    // 左肩窩過渡（略縮）
    DrawScaledSphere((Vector3){0.195f, 0.355f, 0.0f}, 0.068f, 0.9f, 0.9f, 0.9f,
                     colors.shirt);                    // 右肩窩過渡
    DrawScaledSphere((Vector3){0.165f, 0.27f, 0.10f}, 0.078f, 0.75f, 1.05f, 0.4f,
                     ShadeColor(colors.shirt, 0.90f));                   // 右肩胛尖端
    // 軀幹幾何細節：十道縱向衣褶、四道橫向褶皺環、胸大肌紋（每側三條）、
    // 腹肌直線兩條與橫紋三條、肩縫、領口與下襬車縫線、拉鍊齒、側縫與背部橫縫。
    {
        int k;
        int s;
        for (k = 0; k < 10; k++) {
            float a = (float)k * 0.6283185f;
            float cx = cosf(a);
            float sz = sinf(a);
            DrawCapsule((Vector3){cx * 0.16f, 0.06f, sz * 0.124f}, (Vector3){cx * 0.172f, 0.32f, sz * 0.134f},
                        0.010f, 3, 8, colors.shirt);   // 縱向衣褶
        }
        DrawCylinderEx((Vector3){0.0f, 0.17f, 0.0f}, (Vector3){0.0f, 0.19f, 0.0f},
                       0.163f, 0.166f, 16, colors.shirt);
        DrawCylinderEx((Vector3){0.0f, 0.21f, 0.0f}, (Vector3){0.0f, 0.23f, 0.0f},
                       0.169f, 0.172f, 16, colors.shirt);
        DrawCylinderEx((Vector3){0.0f, 0.30f, 0.0f}, (Vector3){0.0f, 0.32f, 0.0f},
                       0.178f, 0.181f, 16, colors.shirt);
        DrawCylinderEx((Vector3){0.0f, 0.37f, 0.0f}, (Vector3){0.0f, 0.39f, 0.0f},
                       0.176f, 0.17f, 16, colors.shirt);
        for (s = -1; s <= 1; s += 2) {
            int j;
            for (j = 0; j < 3; j++) {
                float yy = 0.30f - (float)j * 0.025f;
                DrawCapsule((Vector3){(float)s * 0.045f, yy, -0.128f},
                            (Vector3){(float)s * 0.125f, yy - 0.005f, -0.088f},
                            0.008f, 3, 8, colors.shirt); // 胸大肌紋
            }
            DrawCapsule((Vector3){(float)s * 0.04f, 0.08f, -0.118f}, (Vector3){(float)s * 0.04f, 0.24f, -0.128f},
                        0.008f, 3, 8, ShadeColor(colors.denim, 0.9f));     // 腹肌直線
            DrawCapsule((Vector3){(float)s * 0.17f, 0.40f, -0.02f}, (Vector3){(float)s * 0.19f, 0.34f, -0.03f},
                        0.01f, 3, 8, ShadeColor(colors.denim, 0.85f));     // 肩縫
            DrawCapsule((Vector3){(float)s * 0.152f, 0.05f, 0.0f}, (Vector3){(float)s * 0.178f, 0.34f, 0.0f},
                        0.009f, 3, 8, colors.shirt);    // 側縫
        }
        for (k = 0; k < 3; k++) {
            float yy = 0.12f + (float)k * 0.05f;
            float zz = -0.122f - (float)k * 0.004f;
            DrawCapsule((Vector3){-0.06f, yy, zz}, (Vector3){0.06f, yy, zz},
                        0.008f, 3, 8, ShadeColor(colors.denim, 0.9f));     // 腹肌橫紋
        }
        for (k = 0; k < 24; k++) {
            float a = (float)k * 0.2617994f;
            float a2 = a + 0.2f;
            DrawCapsule((Vector3){cosf(a) * 0.098f, 0.472f, sinf(a) * 0.098f},
                        (Vector3){cosf(a2) * 0.098f, 0.472f, sinf(a2) * 0.098f},
                        0.007f, 3, 8, colors.zipper);                      // 領口車縫（16 段）
            DrawCapsule((Vector3){cosf(a) * 0.158f, 0.032f, sinf(a) * 0.123f},
                        (Vector3){cosf(a2) * 0.158f, 0.032f, sinf(a2) * 0.123f},
                        0.007f, 3, 8, ShadeColor(colors.denim, 0.9f));     // 下襬車縫（16 段）
        }
        for (k = 0; k < 65; k++) {
            DrawScaledSphere((Vector3){0.0f, 0.15f + (float)k * 0.0035f, -0.122f - (float)k * 0.0003f},
                             0.011f, 0.8f, 0.8f, 0.8f, colors.zipper);    // 拉鍊齒（45 顆）
        }
        DrawCapsule((Vector3){-0.12f, 0.40f, 0.115f}, (Vector3){0.12f, 0.40f, 0.115f},
                    0.009f, 3, 8, colors.shirt);        // 背部橫縫
    }
    // 帽T追加衣褶網格：24 道縱向衣褶×2 段、6 排橫向微褶×12 段、10 道橫向褶皺環、
    // 下襬 24 條羅紋、袋鼠口袋＋車縫、連帽本體＋帽緣＋抽繩（末端隨步頻擺動）、
    // 胸前徽章、肩縫／側縫／背部橫縫車縫弧、腹肌線加強（純視覺細節）。
    {
        int k;
        int s;
        float sway = sinf(runCycle * 2.0f) * 0.008f + sinf(airTime * 24.0f) * 0.005f;
        for (k = 0; k < 24; k++) {
            float a = (float)k * 0.2617994f;
            float cx = cosf(a);
            float sz = sinf(a);
            Color fold = ShadeColor(colors.shirt, (k % 2) ? 0.93f : 0.97f);
            DrawCapsule((Vector3){cx * 0.155f, 0.05f, sz * 0.121f}, (Vector3){cx * 0.168f, 0.19f, sz * 0.131f},
                        0.009f, 3, 8, fold);
            DrawCapsule((Vector3){cx * 0.168f, 0.19f, sz * 0.131f}, (Vector3){cx * 0.178f, 0.33f, sz * 0.139f},
                        0.009f, 3, 8, fold);
        }
        for (k = 0; k < 6; k++) {
            float yy = 0.09f + (float)k * 0.06f;
            float rx = 0.154f + (float)k * 0.005f;
            float rz = rx * 0.78f;
            int j;
            for (j = 0; j < 12; j++) {
                float a = (float)j * 0.5235988f;
                float a2 = a + 0.3f;
                DrawCapsule((Vector3){cosf(a) * rx, yy, sinf(a) * rz},
                            (Vector3){cosf(a2) * rx, yy, sinf(a2) * rz},
                            0.008f, 3, 8, colors.shirt);
            }
        }
        for (k = 0; k < 10; k++) {
            float yy = 0.06f + (float)k * 0.038f;
            float rr = 0.152f + yy * 0.04f;
            DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy + 0.018f, 0.0f},
                           rr + 0.002f, rr + 0.003f, 16, ShadeColor(colors.shirt, (k % 2) ? 0.9f : 0.95f));
        }
        for (k = 0; k < 24; k++) {
            float a = (float)k * 0.2617994f;
            DrawCapsule((Vector3){cosf(a) * 0.152f, 0.015f, sinf(a) * 0.119f},
                        (Vector3){cosf(a) * 0.154f, 0.055f, sinf(a) * 0.12f},
                        0.009f, 3, 8, ShadeColor(colors.denim, 0.95f));   // 下襬羅紋
        }
        // 白T胸前小口袋（左胸）：主體橢圓＋上緣斜口＋橢圓車縫（取代舊袋鼠口袋位置）。
        DrawScaledSphere((Vector3){-0.095f, 0.30f, -0.13f}, 0.07f, 0.75f, 0.85f, 0.4f,
                         colors.shirt);
        DrawCapsule((Vector3){-0.14f, 0.345f, -0.125f}, (Vector3){-0.05f, 0.345f, -0.125f},
                    0.012f, 3, 8, ShadeColor(colors.denim, 0.9f));        // 口袋上緣
        for (k = 0; k < 12; k++) {
            float a = (float)k * 0.5235988f;
            float a2 = a + 0.4f;
            DrawCapsule((Vector3){-0.095f + cosf(a) * 0.055f, 0.30f + sinf(a) * 0.045f, -0.155f},
                        (Vector3){-0.095f + cosf(a2) * 0.055f, 0.30f + sinf(a2) * 0.045f, -0.155f},
                        0.007f, 3, 8, ShadeColor(colors.denim, 0.9f));     // 口袋車縫
        }
        // 圓領（取代連帽）：頸口主體橢圓＋領緣八段羅紋弧（抽繩已移除）。
        DrawScaledSphere((Vector3){0.0f, 0.455f, 0.01f}, 0.09f, 1.25f, 0.55f, 0.95f,
                         ShadeColor(colors.denim, 0.95f));               // 圓領主體
        for (k = 0; k < 8; k++) {
            float a = (float)k * 0.7853982f;
            float a2 = a + 0.55f;
            DrawCapsule((Vector3){cosf(a) * 0.095f, 0.475f, sinf(a) * 0.08f},
                        (Vector3){cosf(a2) * 0.095f, 0.475f, sinf(a2) * 0.08f},
                        0.012f, 3, 8, ShadeColor(colors.denim, 1.05f));    // 領緣羅紋
        }
        (void)sway; // 白T無抽繩；sway 變數保留供後續車縫弧共用相位
        for (k = 0; k < 8; k++) {
            float a = (float)k * 0.7853982f;
            DrawSphere((Vector3){-0.095f + cosf(a) * 0.018f, 0.315f + sinf(a) * 0.018f, -0.132f},
                       0.01f, colors.zipper);                              // 胸前徽章八球環
        }
        for (s = -1; s <= 1; s += 2) {
            int j;
            for (j = 0; j < 14; j++) {
                float t0 = (float)j / 13.0f;
                float t1 = (float)(j + 1) / 13.0f;
                DrawCapsule((Vector3){(float)s * (0.16f + 0.04f * t0), 0.40f - 0.07f * t0 * t0, -0.02f - 0.01f * t0},
                            (Vector3){(float)s * (0.16f + 0.04f * t1), 0.40f - 0.07f * t1 * t1, -0.02f - 0.01f * t1},
                            0.007f, 3, 8, ShadeColor(colors.denim, 0.85f)); // 肩縫車縫
                DrawCapsule((Vector3){(float)s * (0.152f + 0.026f * t0), 0.06f + 0.28f * t0, 0.0f},
                            (Vector3){(float)s * (0.152f + 0.026f * t1), 0.06f + 0.28f * t1, 0.0f},
                            0.007f, 3, 8, colors.shirt); // 側縫車縫
            }
        }
        for (k = 0; k < 12; k++) {
            float x0 = -0.12f + (float)k * 0.02f;
            float x1 = x0 + 0.02f;
            float z0 = 0.13f * sqrtf(1.0f - (x0 / 0.17f) * (x0 / 0.17f));
            float z1 = 0.13f * sqrtf(1.0f - (x1 / 0.17f) * (x1 / 0.17f));
            DrawCapsule((Vector3){x0, 0.38f, z0}, (Vector3){x1, 0.38f, z1},
                        0.007f, 3, 8, colors.shirt);    // 背部橫縫車縫
        }
        for (k = 0; k < 4; k++) {
            float fx = ((float)k - 1.5f) * 0.0467f;
            DrawCapsule((Vector3){fx, 0.07f, -0.112f}, (Vector3){fx, 0.25f, -0.124f},
                        0.007f, 3, 8, ShadeColor(colors.denim, 0.9f));      // 腹肌直線加強
            DrawCapsule((Vector3){-0.055f, 0.10f + (float)k * 0.05f, -0.118f - (float)k * 0.003f},
                        (Vector3){0.0f, 0.10f + (float)k * 0.05f, -0.118f - (float)k * 0.003f},
                        0.007f, 3, 8, ShadeColor(colors.denim, 0.9f));      // 腹肌橫紋左半
            DrawCapsule((Vector3){0.0f, 0.10f + (float)k * 0.05f, -0.118f - (float)k * 0.003f},
                        (Vector3){0.055f, 0.10f + (float)k * 0.05f, -0.118f - (float)k * 0.003f},
                        0.007f, 3, 8, ShadeColor(colors.denim, 0.9f));      // 腹肌橫紋右半
        }
        DrawCapsule((Vector3){0.0f, 0.135f, -0.135f}, (Vector3){0.0f, 0.11f, -0.14f},
                    0.01f, 3, 8, colors.zipper);                            // 拉鍊頭
        DrawSphere((Vector3){0.0f, 0.10f, -0.14f}, 0.014f, colors.zipper); // 拉環
    }
    // 袖子軀幹追加衣褶網格：橫向微褶第二網格（8 排×20 段）＋縱向衣褶偏移組（24 道×2 段）＋褶皺環 12 道。
    {
        int k;
        for (k = 0; k < 8; k++) {
            float yy = 0.07f + (float)k * 0.045f;
            float rx = 0.152f + (float)k * 0.004f;
            float rz = rx * 0.78f;
            int j;
            for (j = 0; j < 36; j++) {
                float a = (float)j * 0.1745329f + 0.13f;
                float a2 = a + 0.15f;
                DrawCapsule((Vector3){cosf(a) * rx, yy, sinf(a) * rz},
                            (Vector3){cosf(a2) * rx, yy, sinf(a2) * rz},
                            0.008f, 3, 8, ShadeColor(colors.shirt, (k % 2) ? 0.93f : 0.97f));
            }
        }
        for (k = 0; k < 36; k++) {
            float a = (float)k * 0.1745329f + 0.13f;
            float cx = cosf(a);
            float sz = sinf(a);
            DrawCapsule((Vector3){cx * 0.156f, 0.04f, sz * 0.122f}, (Vector3){cx * 0.169f, 0.19f, sz * 0.132f},
                        0.009f, 3, 8, ShadeColor(colors.shirt, 0.94f));
            DrawCapsule((Vector3){cx * 0.169f, 0.19f, sz * 0.132f}, (Vector3){cx * 0.179f, 0.34f, sz * 0.14f},
                        0.009f, 3, 8, ShadeColor(colors.shirt, 0.94f));
        }
        for (k = 0; k < 12; k++) {
            float yy = 0.05f + (float)k * 0.033f;
            float rr = 0.151f + yy * 0.04f;
            DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy + 0.016f, 0.0f},
                           rr + 0.002f, rr + 0.003f, 16, ShadeColor(colors.shirt, (k % 2) ? 0.9f : 0.95f));
        }
    }
    // 黑色書包（背側 +Z）：隨步頻與垂直速度小幅前後晃動（樞軸在包頂），加入次級生命感。
    {
        float bpPitch = sinf(runCycle * 2.0f - 0.9f) * 2.5f
                      + ClampFloat(-verticalVelocity * 0.3f, -4.0f, 4.0f)
                      + sinf(airTime * 23.0f) * 1.5f;
        rlPushMatrix();
        rlTranslatef(0.0f, 0.34f, 0.16f);
        rlRotatef(bpPitch, 1.0f, 0.0f, 0.0f);
        rlScalef(0.9f, 1.0f, 1.0f); // 背包略窄一點（寬度 -10%）
        rlTranslatef(0.0f, -0.34f, -0.16f);
        DrawBackpackLocal(colors);
        rlPopMatrix();
    }
    DrawCapsule((Vector3){0.0f, 0.38f, -0.142f}, (Vector3){0.0f, 0.13f, -0.122f},
                0.012f, 3, 8, colors.zipper);                            // 銀色拉鍊（前襟 -Z）
    DrawCylinderEx((Vector3){0.0f, 0.40f, 0.0f}, (Vector3){0.0f, 0.455f, 0.0f},
                   0.102f, 0.094f, 14, ShadeColor(colors.denim, 0.95f)); // 圓領（降低以顯露脖子）
    // 雙臂子節點：肩 -> 肘 -> 手（肩距 ±0.225）。
    DrawArmLocal(-0.215f, -1.0f, pose->shoulderLeftDeg, pose->shoulderOutLeftDeg,
                 pose->elbowLeftDeg, colors);
    DrawArmLocal(0.215f, 1.0f, pose->shoulderRightDeg, pose->shoulderOutRightDeg,
                 pose->elbowRightDeg, colors);
    // 頸／頭子節點：頭部反向補償軀幹俯仰維持注視前方（目標值由 BuildTargetPose 給）。
    rlPushMatrix();
    rlTranslatef(0.0f, 0.44f, 0.0f);
    rlRotatef(pose->headPitchDeg, 1.0f, 0.0f, 0.0f);
    rlRotatef(pose->headYawDeg, 0.0f, 1.0f, 0.0f);
    DrawHeadLocal(colors);
    rlPopMatrix();
    rlPopMatrix();
}

// 階層骨架繪製：根節點（腳底中心，換道側傾＋彈性縮放）-> 骨盆（橢圓骨盆＋雙腿＋胸腔）。
static void DrawRigPlayer(const Player *player, const PlayerRigPose *pose)
{
    Vector3 base = player->position;
    float scaleY = pose->scaleY > 0.0f ? pose->scaleY : 1.0f;
    float scaleXZ = pose->scaleXZ > 0.0f ? pose->scaleXZ : 1.0f;
    rlPushMatrix();
    rlTranslatef(base.x, base.y, base.z);
    rlRotatef(-laneRoll * RAD2DEG, 0.0f, 0.0f, 1.0f);
    rlScalef(scaleXZ, scaleY, scaleXZ);
    // 骨盆 Root 節點。
    rlPushMatrix();
    rlTranslatef(0.0f, pose->pelvisHeight, 0.0f);
    rlRotatef(pose->pelvisPitchDeg, 1.0f, 0.0f, 0.0f);
    rlRotatef(pose->pelvisYawDeg, 0.0f, 1.0f, 0.0f);
    rlRotatef(pose->pelvisRollDeg, 0.0f, 0.0f, 1.0f);
    DrawScaledSphere((Vector3){0.0f, 0.0f, 0.0f}, 0.165f, 1.02f, 0.72f, 0.90f, // 骨盆收窄
                     pose->colors.pants);
    // 髂嵴（iliac crest）：骨盆前側左右兩顆扁橢圓骨標誌，髖關節上方微凸。
    DrawScaledSphere((Vector3){-0.115f, 0.02f, -0.055f}, 0.05f, 1.1f, 0.6f, 0.8f,
                     ShadeColor(pose->colors.pants, 1.1f));
    DrawScaledSphere((Vector3){0.115f, 0.02f, -0.055f}, 0.05f, 1.1f, 0.6f, 0.8f,
                     ShadeColor(pose->colors.pants, 1.1f));
    // 骨盆細節：六顆腰襻、前後腰圍縫線、雙側臀肌球、前側口袋縫線與鈕扣（純視覺）。
    {
        int k;
        for (k = 0; k < 20; k++) {
            float a = (float)k * 0.3141593f;
            DrawCapsule((Vector3){cosf(a) * 0.145f, 0.02f, sinf(a) * 0.112f},
                        (Vector3){cosf(a) * 0.145f, 0.10f, sinf(a) * 0.112f},
                        0.012f, 3, 8, ShadeColor(pose->colors.pants, 0.8f)); // 腰襻
        }
        DrawCapsule((Vector3){-0.07f, 0.06f, -0.135f}, (Vector3){0.07f, 0.06f, -0.135f},
                    0.01f, 3, 8, ShadeColor(pose->colors.pants, 0.85f));  // 前腰縫
        DrawCapsule((Vector3){-0.07f, 0.06f, 0.135f}, (Vector3){0.07f, 0.06f, 0.135f},
                    0.01f, 3, 8, ShadeColor(pose->colors.pants, 0.85f));  // 後腰縫
        DrawCapsule((Vector3){-0.07f, 0.02f, -0.115f}, (Vector3){-0.11f, -0.05f, -0.095f},
                    0.009f, 3, 8, ShadeColor(pose->colors.pants, 0.8f));  // 左口袋縫
        DrawCapsule((Vector3){0.07f, 0.02f, -0.115f}, (Vector3){0.11f, -0.05f, -0.095f},
                    0.009f, 3, 8, ShadeColor(pose->colors.pants, 0.8f));  // 右口袋縫
        DrawScaledSphere((Vector3){-0.08f, -0.02f, 0.09f}, 0.07f, 0.9f, 0.9f, 0.6f,
                         ShadeColor(pose->colors.pants, 0.95f));          // 左臀肌
        DrawScaledSphere((Vector3){0.08f, -0.02f, 0.09f}, 0.07f, 0.9f, 0.9f, 0.6f,
                         ShadeColor(pose->colors.pants, 0.95f));          // 右臀肌
        DrawScaledSphere((Vector3){0.0f, 0.075f, -0.128f}, 0.018f, 1.0f, 1.0f, 0.6f,
                         pose->colors.denim);                              // 鈕扣
    }
    // 髖窩過渡球：骨盆與大腿根銜接（扭轉／抬腿時不露縫）。
    DrawScaledSphere((Vector3){-0.105f, -0.01f, 0.02f}, 0.085f, 0.92f, 0.95f, 0.95f,
                     ShadeColor(pose->colors.pants, 0.95f));
    DrawScaledSphere((Vector3){0.105f, -0.01f, 0.02f}, 0.085f, 0.92f, 0.95f, 0.95f,
                     ShadeColor(pose->colors.pants, 0.95f));
    // 褲腰追加細節：腰帶環帶十二段、前側放射摺痕八條、後袋貼布兩片＋車縫、
    // 兩側縫線車縫、臀下摺痕四條與門襟車縫六段（純視覺）。
    {
        int k;
        int s;
        for (k = 0; k < 36; k++) {
            float a = (float)k * 0.1745329f;
            float a2 = a + 0.14f;
            DrawCapsule((Vector3){cosf(a) * 0.15f, 0.085f, sinf(a) * 0.115f},
                        (Vector3){cosf(a2) * 0.15f, 0.085f, sinf(a2) * 0.115f},
                        0.014f, 3, 8, ShadeColor(pose->colors.denim, 0.95f)); // 腰帶環帶
        }
        for (k = 0; k < 20; k++) {
            float xx = -0.12f + (float)k * 0.0126f;
            DrawCapsule((Vector3){xx, 0.05f, -0.128f}, (Vector3){xx * 1.15f, -0.03f, -0.118f},
                        0.007f, 3, 8, ShadeColor(pose->colors.pants, 0.92f)); // 前側放射摺痕
        }
        for (s = -1; s <= 1; s += 2) {
            int j;
            DrawScaledSphere((Vector3){(float)s * 0.085f, 0.0f, 0.115f}, 0.055f, 1.1f, 1.15f, 0.45f,
                             ShadeColor(pose->colors.pants, 0.92f));       // 後袋貼布
            for (j = 0; j < 12; j++) {
                float a = (float)j * 0.5235988f;
                float a2 = a + 0.4f;
                DrawCapsule((Vector3){(float)s * 0.085f + cosf(a) * 0.045f, sinf(a) * 0.05f, 0.14f},
                            (Vector3){(float)s * 0.085f + cosf(a2) * 0.045f, sinf(a2) * 0.05f, 0.14f},
                            0.006f, 3, 8, ShadeColor(pose->colors.pants, 1.15f)); // 後袋車縫
            }
            for (j = 0; j < 12; j++) {
                float yy = 0.06f - (float)j * 0.013f;
                DrawCapsule((Vector3){(float)s * 0.188f, yy, 0.0f}, (Vector3){(float)s * 0.188f, yy - 0.011f, 0.0f},
                            0.007f, 3, 8, ShadeColor(pose->colors.pants, 1.1f)); // 側縫車縫
            }
            for (j = 0; j < 2; j++) {
                DrawCapsule((Vector3){(float)s * 0.04f, -0.075f - (float)j * 0.015f, 0.115f},
                            (Vector3){(float)s * 0.13f, -0.075f - (float)j * 0.015f, 0.115f},
                            0.008f, 3, 8, ShadeColor(pose->colors.pants, 0.85f)); // 臀下摺痕
            }
        }
        for (k = 0; k < 16; k++) {
            float yy = 0.07f - (float)k * 0.006f;
            DrawCapsule((Vector3){0.0f, yy, -0.135f}, (Vector3){0.0f, yy - 0.005f, -0.135f},
                        0.006f, 3, 8, ShadeColor(pose->colors.denim, 0.8f)); // 門襟車縫
        }
    }
    DrawLegLocal(-0.105f, pose->hipLeftDeg, pose->kneeLeftDeg, pose->ankleLeftDeg,
                 pose->colors);
    DrawLegLocal(0.105f, pose->hipRightDeg, pose->kneeRightDeg, pose->ankleRightDeg,
                 pose->colors);
    DrawTorsoAndHead(pose);
    rlPopMatrix();
    rlPopMatrix();
}
// 建構本幀目標姿勢：依狀態（碰撞＞滑行＞蓄力＞上升＞下落＞落地＞奔跑）填入全部關節角度。
// 奔跑膝蓋帶相位延遲：以 sin(p-0.85) 讓小腿在 Recovery（腿由後往前擺）時大幅向後勾起 70～95 度，
// 著地前再伸直；手臂肘彎 80～105 度與對側腳反向擺動、前擺時外展收小形成向中線內收的弧度。
static void BuildTargetPose(const Player *player, PlayerRigPose *pose)
{
    *pose = (PlayerRigPose){0};
    pose->pelvisHeight = 0.98f;
    pose->scaleY = 1.0f;
    pose->scaleXZ = 1.0f;
    pose->colors = NormalPalette();

    // 碰撞反應：軀幹後仰、雙手前後張開、雙腿前後交錯，並紅色閃爍。
    if (IsPlayerHit(player)) {
        bool flash = ((int)(hitTimeLeft / 0.12f) % 2) == 0;
        pose->pelvisHeight = 0.85f;
        pose->pelvisPitchDeg = 14.0f;
        pose->pelvisYawDeg = -10.0f;
        pose->pelvisRollDeg = 8.0f;
        pose->torsoPitchDeg = 48.0f;
        pose->torsoYawDeg = 14.0f;
        pose->headPitchDeg = -20.0f;
        pose->shoulderLeftDeg = -55.0f;
        pose->shoulderRightDeg = 5.0f;
        pose->shoulderOutLeftDeg = 30.0f;
        pose->shoulderOutRightDeg = 30.0f;
        pose->elbowLeftDeg = 30.0f;
        pose->elbowRightDeg = 25.0f;
        pose->hipLeftDeg = 22.0f;
        pose->kneeLeftDeg = -18.0f;
        pose->ankleLeftDeg = 10.0f;
        pose->hipRightDeg = -28.0f;
        pose->kneeRightDeg = -42.0f;
        pose->ankleRightDeg = 16.0f;
        pose->colors = flash ? FlashPalette() : NormalPalette();
        return;
    }

    // 滑行：空中急墜為前傾收腿，著地為帥氣側身滑剷（骨盆貼地、上身後仰側扭、雙臂張開平衡）。
    if (IsPlayerSliding(player)) {
        if (player->position.y > 0.0f) {
            // 空中按 S 急墜：身體前傾收腿加速下壓。
            pose->pelvisHeight = 0.80f;
            pose->pelvisPitchDeg = -14.0f;
            pose->torsoPitchDeg = -38.0f;
            pose->headPitchDeg = 20.0f;
            pose->hipLeftDeg = 58.0f;
            pose->kneeLeftDeg = -72.0f;
            pose->ankleLeftDeg = -18.0f;
            pose->hipRightDeg = 38.0f;
            pose->kneeRightDeg = -52.0f;
            pose->ankleRightDeg = 8.0f;
            pose->shoulderLeftDeg = -42.0f;
            pose->shoulderRightDeg = -30.0f;
            pose->shoulderOutLeftDeg = 16.0f;
            pose->shoulderOutRightDeg = 20.0f;
            pose->elbowLeftDeg = 28.0f;
            pose->elbowRightDeg = 24.0f;
            // 空中急墜中的平衡微抖：手腳反相小幅擺動約 2 度（著地轉滑行後消失）。
            pose->shoulderOutRightDeg += 2.5f * sinf(airTime * 23.0f);
            pose->shoulderOutLeftDeg -= 2.5f * sinf(airTime * 23.0f);
            pose->ankleLeftDeg += 2.2f * sinf(airTime * 25.0f);
            pose->ankleRightDeg -= 2.2f * sinf(airTime * 25.0f);
        } else {
            // 著地側身滑剷：骨盆約 Y=0.35、上半身後仰並側扭約 20 度。
            pose->pelvisHeight = 0.32f;
            pose->pelvisPitchDeg = 10.0f;
            pose->pelvisYawDeg = 8.0f;
            pose->pelvisRollDeg = 10.0f;
            pose->torsoPitchDeg = 56.0f;
            pose->torsoYawDeg = 20.0f;
            pose->torsoRollDeg = -8.0f;
            pose->headPitchDeg = -30.0f;
            pose->headYawDeg = -18.0f;
            // 前導（右）腿筆直前伸貼地、後側（左）腿膝蓋向內折疊收在身下。
            pose->hipRightDeg = 88.0f;
            pose->kneeRightDeg = -2.0f;
            pose->ankleRightDeg = -14.0f;
            pose->hipLeftDeg = 50.0f;
            pose->kneeLeftDeg = -128.0f;
            pose->ankleLeftDeg = 22.0f;
            // 雙臂向兩側張開維持平衡。
            pose->shoulderLeftDeg = -18.0f;
            pose->elbowLeftDeg = 18.0f;
            pose->shoulderOutLeftDeg = 65.0f;
            pose->shoulderRightDeg = 28.0f;
            pose->elbowRightDeg = 38.0f;
            pose->shoulderOutRightDeg = 60.0f;
        }
        return;
    }

    // 起跳蓄力：離地前約 0.05 秒微蹲（骨盆下沉、雙膝彎、雙臂後擺），再彈起。
    if (jumpAnticipationLeft > 0.0f && IsPlayerGrounded(player)) {
        pose->pelvisHeight = 0.88f;
        pose->pelvisPitchDeg = -8.0f;
        pose->pelvisYawDeg = -6.0f;
        pose->torsoPitchDeg = -20.0f;
        pose->torsoYawDeg = 6.0f;
        pose->headPitchDeg = 12.0f;
        pose->hipLeftDeg = 28.0f;
        pose->hipRightDeg = 28.0f;
        pose->kneeLeftDeg = -55.0f;
        pose->kneeRightDeg = -55.0f;
        pose->ankleLeftDeg = -12.0f;
        pose->ankleRightDeg = -12.0f;
        pose->shoulderLeftDeg = -28.0f;
        pose->shoulderRightDeg = -28.0f;
        pose->shoulderOutLeftDeg = 14.0f;
        pose->shoulderOutRightDeg = 14.0f;
        pose->elbowLeftDeg = 28.0f;
        pose->elbowRightDeg = 28.0f;
        pose->scaleY = 0.94f;
        pose->scaleXZ = 1.04f;
        return;
    }

    // 起跳上升：左腳屈膝高抬明顯、右腳屈膝次之，雙手直接對稱向兩側張開（外展約 55 度）平衡身體。
    if (IsPlayerRising(player)) {
        pose->pelvisHeight = 1.00f;
        pose->pelvisPitchDeg = -6.0f;
        pose->pelvisYawDeg = -10.0f;
        pose->pelvisRollDeg = 4.0f;
        pose->torsoPitchDeg = -12.0f;
        pose->torsoYawDeg = 12.0f + laneRoll * RAD2DEG * 0.5f;
        pose->torsoRollDeg = -4.0f;
        pose->headPitchDeg = 8.0f;
        pose->headYawDeg = -6.0f;
        pose->hipLeftDeg = 72.0f;          // 高抬膝（前導左腿，屈膝明顯）
        pose->kneeLeftDeg = -100.0f;
        pose->ankleLeftDeg = -14.0f;
        pose->hipRightDeg = -18.0f;        // 右腿屈膝次之（明顯但不及左腿）
        pose->kneeRightDeg = -55.0f;
        pose->ankleRightDeg = 12.0f;
        pose->shoulderRightDeg = 25.0f;    // 起跳直接雙手對稱張開平衡（不再單手先前伸）
        pose->elbowRightDeg = 35.0f;
        pose->shoulderOutRightDeg = 55.0f;
        pose->shoulderLeftDeg = 25.0f;
        pose->elbowLeftDeg = 35.0f;
        pose->shoulderOutLeftDeg = 55.0f;
        // 空中平衡微抖：雙手與雙腳以高頻（約 19～25 rad/s）小幅反相擺動（2～3 度），
        // 隨 airTime 相位變化，像在空中不斷微調重心；著地後 airTime 歸零、不殘留。
        {
            float trem = sinf(airTime * 23.0f);
            pose->shoulderOutRightDeg += 3.5f * trem;
            pose->shoulderOutLeftDeg -= 3.5f * trem;
            pose->shoulderRightDeg += 2.5f * sinf(airTime * 19.0f);
            pose->shoulderLeftDeg -= 2.5f * sinf(airTime * 19.0f);
            pose->ankleLeftDeg += 2.5f * sinf(airTime * 25.0f);
            pose->ankleRightDeg -= 2.5f * sinf(airTime * 25.0f);
            // 只抖手腳且幅度減半：髖／膝與骨盆側傾不加入抖動，避免整個人晃動。
        }
        pose->scaleY = 1.05f;
        pose->scaleXZ = 0.97f;
        // 滯空感（上升接近頂點）：vy 越小姿勢越展開——雙臂再外張、抬膝腿伸展一點、拉伸加深。
        {
            float hang = ClampFloat(1.0f - verticalVelocity / 3.0f, 0.0f, 1.0f);
            pose->shoulderOutRightDeg += 6.0f * hang;
            pose->shoulderOutLeftDeg += 6.0f * hang;
            pose->kneeLeftDeg += 12.0f * hang;
            pose->hipLeftDeg -= 6.0f * hang;
            pose->scaleY += 0.03f * hang;
        }
        return;
    }

    // 空中下落：雙臂向兩側張開平衡身體，隨下落速度加深收腿，準備著地前伸腳。
    if (IsPlayerFalling(player)) {
        float fallAmt = ClampFloat(-verticalVelocity / 8.0f, 0.0f, 1.0f);
        pose->pelvisHeight = 0.97f;
        pose->pelvisPitchDeg = -4.0f;
        pose->pelvisYawDeg = -6.0f;
        pose->torsoPitchDeg = -8.0f - 4.0f * fallAmt;
        pose->torsoYawDeg = 6.0f + laneRoll * RAD2DEG * 0.5f;
        pose->headPitchDeg = 6.0f + 3.0f * fallAmt;
        pose->hipLeftDeg = 40.0f + 10.0f * fallAmt;
        pose->kneeLeftDeg = -(48.0f + 16.0f * fallAmt);   // 左腳屈膝明顯
        pose->ankleLeftDeg = -6.0f;
        pose->hipRightDeg = 16.0f + 8.0f * fallAmt;
        pose->kneeRightDeg = -(26.0f + 8.0f * fallAmt);   // 右腳屈膝次之
        pose->ankleRightDeg = 10.0f + 6.0f * fallAmt;
        pose->shoulderLeftDeg = -24.0f - 8.0f * fallAmt;
        pose->shoulderRightDeg = -18.0f - 6.0f * fallAmt;
        pose->shoulderOutLeftDeg = 48.0f;
        pose->shoulderOutRightDeg = 48.0f;
        pose->elbowLeftDeg = 30.0f;
        pose->elbowRightDeg = 30.0f;
        // 滯空感（下落初期接近頂點）：雙臂再外張、雙腿伸展、拉伸加深，頂點停留感明顯。
        {
            float hangF = ClampFloat(1.0f - fabsf(verticalVelocity) / 2.5f, 0.0f, 1.0f);
            pose->shoulderOutRightDeg += 7.0f * hangF;
            pose->shoulderOutLeftDeg += 7.0f * hangF;
            pose->kneeLeftDeg += 10.0f * hangF;
            pose->kneeRightDeg += 10.0f * hangF;
            pose->hipLeftDeg -= 5.0f * hangF;
            pose->scaleY = 1.0f + 0.04f * hangF;
            pose->pelvisHeight += 0.015f * hangF;
        }
        // 空中平衡微抖（下落越快越明顯）：手腳反相高頻擺動約 5～7 度。
        {
            float amp = 1.0f + 0.8f * fallAmt;
            float trem = sinf(airTime * 23.0f);
            pose->shoulderOutRightDeg += 3.5f * amp * trem;
            pose->shoulderOutLeftDeg -= 3.5f * amp * trem;
            pose->shoulderRightDeg += 2.5f * amp * sinf(airTime * 19.0f);
            pose->shoulderLeftDeg -= 2.5f * amp * sinf(airTime * 19.0f);
            pose->ankleLeftDeg += 2.5f * amp * sinf(airTime * 25.0f);
            pose->ankleRightDeg -= 2.5f * amp * sinf(airTime * 25.0f);
            // 只抖手腳：髖／膝與骨盆側傾不加入抖動。
        }
        return;
    }

    // 落地緩衝：雙膝微彎、重心下沉吸震，深度隨緩衝剩餘時間由深到淺（約 0.12 秒膝蓋緩衝）。
    if (IsPlayerLanding(player)) {
        float landBlend = ClampFloat(landTimeLeft / PLAYER_LAND_DURATION, 0.0f, 1.0f);
        pose->pelvisHeight = 0.98f - 0.13f * landBlend;
        pose->torsoPitchDeg = -18.0f;
        pose->pelvisYawDeg = -6.0f;
        pose->torsoYawDeg = 6.0f + laneRoll * RAD2DEG * 0.5f;
        pose->headPitchDeg = 11.0f;
        pose->hipLeftDeg = 36.0f;
        pose->kneeLeftDeg = -44.0f;
        pose->ankleLeftDeg = -10.0f;
        pose->hipRightDeg = 28.0f;
        pose->kneeRightDeg = -38.0f;
        pose->ankleRightDeg = -8.0f;
        pose->shoulderLeftDeg = 30.0f;
        pose->shoulderRightDeg = 30.0f;
        pose->shoulderOutLeftDeg = 20.0f;
        pose->shoulderOutRightDeg = 20.0f;
        pose->elbowLeftDeg = 58.0f;
        pose->elbowRightDeg = 58.0f;
        pose->scaleY = 1.0f - 0.07f * landBlend;
        pose->scaleXZ = 1.0f + 0.04f * landBlend;
        return;
    }

    // 奔跑（預設）：骨盆雙倍頻彈跳＋微扭，胸腔反向扭轉並隨速度前傾 12～18 度，頭部抬正看前方。
    {
        float swing = sinf(runCycle);
        float absSwing = swing >= 0.0f ? swing : -swing;
        float angleFactor = ClampFloat(currentRunSpeed / RUN_SPEED, 0.9f, 1.25f);
        float leftArmSwing = -swing;
        float rightArmSwing = swing;
        float leftForward = leftArmSwing > 0.0f ? leftArmSwing : 0.0f;
        float rightForward = rightArmSwing > 0.0f ? rightArmSwing : 0.0f;
        const float halfCircle = 3.14159265f; // 對腳相位差半圈（PI 巨集已被 raylib 占用）
        pose->pelvisHeight = 0.975f + 0.034f * absSwing;
        pose->pelvisPitchDeg = -3.0f;
        pose->pelvisYawDeg = -16.0f * swing * angleFactor; // 腰扭加大（與胸腔反向總扭轉約 32 度）
        pose->pelvisRollDeg = 4.5f * swing;
        pose->torsoPitchDeg = -ClampFloat(12.0f + 0.9f * currentRunSpeed, 16.0f, 22.0f); // 前傾加深（8m/s 時約 -19 度）
        pose->torsoYawDeg = 16.0f * swing * angleFactor + laneRoll * RAD2DEG * 0.5f;
        pose->torsoRollDeg = -4.0f * swing;
        pose->headPitchDeg = -pose->torsoPitchDeg * 0.62f;
        pose->headYawDeg = -pose->torsoYawDeg * 0.45f;
        // 大腿前後大幅擺動（前 +55／後 -38，隨速度放大）。
        pose->hipLeftDeg = ClampFloat((swing >= 0.0f ? 68.0f : 48.0f) * swing * angleFactor, -58.0f, 75.0f);
        pose->hipRightDeg = ClampFloat((-swing >= 0.0f ? 68.0f : 48.0f) * -swing * angleFactor, -58.0f, 75.0f);
        // 膝蓋相位延遲：Recovery（腿由後往前擺）時向後勾起 70～95 度，著地前再伸直。
        pose->kneeLeftDeg = -ClampFloat((58.0f - 44.0f * sinf(runCycle - 0.85f)) * angleFactor, 12.0f, 105.0f);
        pose->kneeRightDeg = -ClampFloat((58.0f - 44.0f * sinf(runCycle + halfCircle - 0.85f)) * angleFactor, 12.0f, 105.0f);
        // 踝：著地前勾腳尖上（負），後蹬時蹬地勾腳背（正）。
        pose->ankleLeftDeg = ClampFloat(-24.0f * swing + 6.0f, -24.0f, 36.0f);
        pose->ankleRightDeg = ClampFloat(24.0f * swing + 6.0f, -24.0f, 36.0f);
        // 手臂與對側腳反向擺動，肘彎 80～105 度；前擺時外展收小，向身體中線內收。
        pose->shoulderLeftDeg = (leftArmSwing >= 0.0f ? 50.0f : 44.0f) * leftArmSwing * angleFactor;
        pose->shoulderRightDeg = (rightArmSwing >= 0.0f ? 50.0f : 44.0f) * rightArmSwing * angleFactor;
        pose->elbowLeftDeg = ClampFloat((84.0f + 20.0f * leftForward) * angleFactor, 76.0f, 108.0f);
        pose->elbowRightDeg = ClampFloat((84.0f + 20.0f * rightForward) * angleFactor, 76.0f, 108.0f);
        pose->shoulderOutLeftDeg = ClampFloat(18.0f - 11.0f * leftForward, 8.0f, 18.0f);
        pose->shoulderOutRightDeg = ClampFloat(18.0f - 11.0f * rightForward, 8.0f, 18.0f);
    }
}

// 全關節指數平滑：每幀以 alpha = 1-exp(-dt/tau) 從目前實際姿勢趨近目標姿勢（全部角度與骨盆高度）。
// 配色不平滑（碰撞閃爍需即時切換）；首次（或重設後）直接對齊目標，避免以零姿勢開局。
static void UpdateRigPoseSmoothing(const Player *player, float dt)
{
    PlayerRigPose target;
    float alpha;
    if (player == NULL) {
        return;
    }
    BuildTargetPose(player, &target);
    if (!rigPoseValid) {
        currentRigPose = target;
        rigPoseValid = true;
        return;
    }
    if (dt <= 0.0f) {
        currentRigPose.colors = target.colors;
        return;
    }
    {
        // 滑行目標姿勢使用更短時間常數（進入滑鏟更俐落），其餘動作維持 0.04 秒平滑回彈。
        float tau = (GetPlayerAction(player) == PLAYER_ACTION_SLIDING) ? 0.022f : PLAYER_RIG_SMOOTH_TAU;
        alpha = 1.0f - expf(-dt / tau);
    }
    currentRigPose.pelvisHeight += (target.pelvisHeight - currentRigPose.pelvisHeight) * alpha;
    currentRigPose.pelvisPitchDeg += (target.pelvisPitchDeg - currentRigPose.pelvisPitchDeg) * alpha;
    currentRigPose.pelvisYawDeg += (target.pelvisYawDeg - currentRigPose.pelvisYawDeg) * alpha;
    currentRigPose.pelvisRollDeg += (target.pelvisRollDeg - currentRigPose.pelvisRollDeg) * alpha;
    currentRigPose.torsoPitchDeg += (target.torsoPitchDeg - currentRigPose.torsoPitchDeg) * alpha;
    currentRigPose.torsoYawDeg += (target.torsoYawDeg - currentRigPose.torsoYawDeg) * alpha;
    currentRigPose.torsoRollDeg += (target.torsoRollDeg - currentRigPose.torsoRollDeg) * alpha;
    currentRigPose.headPitchDeg += (target.headPitchDeg - currentRigPose.headPitchDeg) * alpha;
    currentRigPose.headYawDeg += (target.headYawDeg - currentRigPose.headYawDeg) * alpha;
    currentRigPose.shoulderLeftDeg += (target.shoulderLeftDeg - currentRigPose.shoulderLeftDeg) * alpha;
    currentRigPose.shoulderRightDeg += (target.shoulderRightDeg - currentRigPose.shoulderRightDeg) * alpha;
    currentRigPose.shoulderOutLeftDeg += (target.shoulderOutLeftDeg - currentRigPose.shoulderOutLeftDeg) * alpha;
    currentRigPose.shoulderOutRightDeg += (target.shoulderOutRightDeg - currentRigPose.shoulderOutRightDeg) * alpha;
    currentRigPose.elbowLeftDeg += (target.elbowLeftDeg - currentRigPose.elbowLeftDeg) * alpha;
    currentRigPose.elbowRightDeg += (target.elbowRightDeg - currentRigPose.elbowRightDeg) * alpha;
    currentRigPose.hipLeftDeg += (target.hipLeftDeg - currentRigPose.hipLeftDeg) * alpha;
    currentRigPose.hipRightDeg += (target.hipRightDeg - currentRigPose.hipRightDeg) * alpha;
    currentRigPose.kneeLeftDeg += (target.kneeLeftDeg - currentRigPose.kneeLeftDeg) * alpha;
    currentRigPose.kneeRightDeg += (target.kneeRightDeg - currentRigPose.kneeRightDeg) * alpha;
    currentRigPose.ankleLeftDeg += (target.ankleLeftDeg - currentRigPose.ankleLeftDeg) * alpha;
    currentRigPose.ankleRightDeg += (target.ankleRightDeg - currentRigPose.ankleRightDeg) * alpha;
    currentRigPose.scaleY += (target.scaleY - currentRigPose.scaleY) * alpha;
    currentRigPose.scaleXZ += (target.scaleXZ - currentRigPose.scaleXZ) * alpha;
    currentRigPose.colors = target.colors;
}
// 細膩多層次動態地面陰影：四層同心橢圓（外→內 alpha 0.03／0.08／0.16／0.26）
// 營造柔邊擴散；中心向左後方微偏移（-0.07, +0.09）呼應右上方光源。
// 跳躍時隨高度縮小至 42% 並淡化，落地瞬間微幅擴散回彈；奔跑時前後伸縮、
// 換道時隨側傾偏移旋轉拉寬，滑行時沿方向拉長約 1.75 倍且中心加深至 0.34。
static void DrawGroundShadow(const Player *player)
{
    static const float layerRadii[4] = {0.56f, 0.47f, 0.39f, 0.32f};
    static const float layerAlphas[4] = {0.03f, 0.08f, 0.16f, 0.26f};
    float heightScale = ClampFloat(1.0f - player->position.y * 0.26f, 0.42f, 1.0f);
    float landSpread = 1.0f;
    float runStretch = 0.0f;
    float scaleX;
    float scaleZ;
    float rotationDeg;
    float centerX = player->position.x - 0.07f + laneRoll * 0.20f;
    float centerZ = player->position.z + 0.09f;
    int layer;
    if (!IsPlayerSliding(player) && !IsPlayerHit(player) && IsPlayerGrounded(player)) {
        float swing = sinf(runCycle);
        runStretch = swing >= 0.0f ? swing : -swing;
    }
    if (IsPlayerLanding(player)) {
        float landBlend = ClampFloat(landTimeLeft / PLAYER_LAND_DURATION, 0.0f, 1.0f);
        landSpread = 1.0f + 0.12f * landBlend; // 落地瞬間擴散回彈
    }
    scaleX = (1.0f - 0.06f * runStretch) * LerpFloat(1.0f, 0.78f, slideBlend) * landSpread;
    scaleZ = (1.0f + 0.20f * runStretch) * LerpFloat(1.0f, 1.75f, slideBlend) * landSpread;
    rotationDeg = (laneRoll * 0.8f + slideBlend * 1.05f) * RAD2DEG;
    rlPushMatrix();
    rlTranslatef(centerX, 0.01f, centerZ);
    rlRotatef(rotationDeg, 0.0f, 1.0f, 0.0f);
    rlScalef(scaleX, 1.0f, scaleZ);
    for (layer = 0; layer < 4; layer++) {
        float alpha = layerAlphas[layer] * heightScale;
        float radius = layerRadii[layer] * heightScale;
        if (layer == 3) {
            // 最內層：滑行時因身體貼地而加深中心（0.26 → 0.34）。
            alpha = LerpFloat(0.26f, 0.34f, slideBlend) * heightScale;
        }
        DrawCylinder((Vector3){0.0f, (float)layer * 0.0015f, 0.0f},
                     radius, radius, 0.02f, 24, Fade(BLACK, alpha));
    }
    rlPopMatrix();
}

void DrawPlayer(const Player *player)
{
    if (player == NULL) {
        return;
    }
    // 尚未更新過姿勢時（例如直接繪製測試或選單首幀）直接對齊目前目標姿勢。
    if (!rigPoseValid) {
        UpdateRigPoseSmoothing(player, 0.0f);
    }
    DrawGroundShadow(player);
    DrawRigPlayer(player, &currentRigPose);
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
    // 即使角色以舊的較深 size 建立，擺動腳跟也不會擴大碰撞盒提前勾到箱子。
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
