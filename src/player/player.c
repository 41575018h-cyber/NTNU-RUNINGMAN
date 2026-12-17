#include "player.h"
#include "gameplay/gameplay.h" // 組員道具統計（GetGameplayItemStats）：特效與保護查詢以此為主、本地計時為備援
#include "gameplay/bridge.h"   // GPSceneReady／GPQuality：判斷組員護盾球體是否實際繪製（去重備援依據）

#include "rlgl.h"   // rlPushMatrix／rlRotatef／rlPopMatrix（階層骨架父子矩陣變換）

#include <stddef.h> // NULL
#include <stdlib.h> // malloc／free（烘焙快取網格建構，僅首次生成時配置）
#include <math.h>   // sinf、cosf、isfinite（擺動計算與速度檢查）

// 站立與滑行時的碰撞盒高度（公尺）。滑行盒頂 0.70：金幣盒下緣為 1.0-0.35=0.65（gameplay 規格），
// 頂部需高於 0.65 才能在滑行時吃到金幣；高架障礙物（施工圍欄）下緣為 1.65-0.45=1.20，
// 0.70 仍低於 1.20 約 0.50 公尺，可照常鑽過。舊值 0.60 低於金幣下緣 0.05，故滑行吃不到金幣。
#define PLAYER_STANDING_HEIGHT 1.8f
#define PLAYER_SLIDING_HEIGHT  0.70f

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

// 六種道具持續時間（秒）：獎學金為即時觸發無持續計時。
#define PLAYER_ID_DURATION       5.0f  // 學生證免疫
#define PLAYER_MAGNET_DURATION   8.0f  // 學分磁鐵
#define PLAYER_ENERGY_DURATION   5.0f  // 能量飲料（+30% 奔跑動畫速度）
#define PLAYER_EXAM_DURATION    10.0f  // 滿分考卷（2 倍分數）
#define PLAYER_PASS_DURATION    10.0f  // 校園通行證（抵擋 1 次碰撞）
#define PLAYER_BURST_DURATION    0.8f  // 獎學金星光噴發特效時間
#define PLAYER_SHATTER_DURATION  0.5f  // 通行證碎裂特效時間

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
    float rootBackOffset;    // 根節點後移量（撞擊跌倒時遠離障礙物，僅 HIT 姿勢非零）
    float scaleXZ;           // 全身橫向擠壓（0 表示 1）
    PlayerPalette colors;    // 目前幀配色（碰撞閃爍時瞬間切換，不平滑）
} PlayerRigPose;

// 目前實際（已平滑）骨架姿勢與有效旗標；Player 結構無此欄位（game.h 不可改），故放模組靜態。
static PlayerRigPose currentRigPose;
static bool rigPoseValid = false;
// 前置宣告：實作在繪圖區段（需要配色函式），由 UpdatePlayer 每幀呼叫。
static void UpdateRigPoseSmoothing(const Player *player, float dt);
// 致命跌倒起手（實作在碰撞反應區段，UpdatePlayer 斜坡正面牆判定需先引用）。
static void StartFatalFall(Player *player);
static void StartDangerCaught(Player *player);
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

// 道具狀態（game.h 無道具欄位、gameplay 尚未實作計時器，故由本模組維護；僅 UpdatePlayer 推進，暫停凍結）。
static float invincibleTimeLeft = 0.0f;    // 學生證免疫剩餘
static float magnetTimeLeft = 0.0f;        // 磁鐵剩餘
static float energyDrinkTimeLeft = 0.0f;   // 能量飲料剩餘
static float examTimeLeft = 0.0f;          // 雙倍分數剩餘
static float passTimeLeft = 0.0f;          // 通行證剩餘
static int passCharges = 0;                // 通行證抵擋次數（0 或 1）
static float prevPassRemaining = 0.0f;     // 上一幀 gameplay 通行證剩餘（偵測消耗→碎裂）
static bool rampPassHit = false;           // 本步撞坡已由通行證抵擋，待玩法結算
static float powerAnimTime = 0.0f;         // 道具特效相位（僅 UpdatePlayer 累加，暫停凍結）
static float scholarshipBurstTimeLeft = 0.0f; // 獎學金噴發特效剩餘
static float shatterTimeLeft = 0.0f;       // 通行證碎裂特效剩餘
static bool scholarshipEvent = false;      // 獎學金剛觸發事件旗標（下一幀 UpdatePlayer 清除）
// 追逐教授共用狀態（單一追逐者假設，與玩家模組靜態一致）。
static bool stumbleChasePending = false;   // PlayerTriggerStumble 待處理的重追請求
static bool caughtPending = false;         // PlayerTriggerStumble 待處理的撲抓請求
static bool playerCaught = false;          // 教授已撲抓玩家（主程式據此 Game Over）
static bool lastChaserNear = false;        // 教授目前是否緊追中（最近一次 UpdateProfessorChaser 結果）
static bool lastChaserOnScreen = false;    // 追逐者目前是否在畫面中（已生成、可見且在玩家後方 6 公尺內）
// 內建自動追逐教授：由 UpdatePlayer／DrawPlayer 直接驅動（main 無需額外呼叫即會執行）。
static ProfessorChaser autoChaser;
static bool autoChaseEnabled = true;

static float jumpAnticipationLeft = 0.0f; // 起跳前微蹲蓄力的剩餘時間

// 地面／斜坡狀態：currentGroundY 為最近一次 UpdatePlayer 查詢到的玩家腳下地面高度
// （未設定查詢回呼時恆為 0.0f，與舊版寫死 Y = 0 的行為相同）；slopePitchDeg 為平滑後的
// 坡度傾斜角（上坡正、下坡負），繪製學生根節點時以小幅傾斜套用於髖部之上。
static float currentGroundY = 0.0f;
static float slopePitchDeg = 0.0f;
static PlayerGroundHeightQuery groundHeightQuery = NULL;
static bool playerIdleMenu = false;   // 目前是否處於主選單待機（由 UpdatePlayerInGame 設定）
static float idleAnimTime = 0.0f;      // 選單呼吸相位（僅 GAME_MENU 推進，暫停凍結）
static float bumpTimeLeft = 0.0f;      // 學生證免疫擋撞後的彈開回穩反應剩餘時間
static float recoilTimeLeft = 0.0f;    // 通行證擋下撞擊的受震後仰反應剩餘時間
// 危機狀態（Danger）：首次輕擦進入 5.5 秒，期間再碰任何障礙即被撲抓；暫停凍結（不經 UpdatePlayer）。
static float dangerTimeLeft = 0.0f;
static float dangerAge = 0.0f;         // 距危機觸發秒數（紅暗角透明度曲線相位）
static float staggerTimeLeft = 0.0f;   // 踉蹌視覺反應剩餘（不影響操作輸入）
static float scrapeGraceTimeLeft = 0.0f; // 輕擦脫離寬限（同障礙物不連續重複觸發）
static float wallGraceTimeLeft = 0.0f; // 通行證擋下正面牆後的暫時寬限（避免下一幀同面牆連續判死）
static bool fatalHitEvent = false;     // 本幀玩家端致命撞擊事件（下一幀 UpdatePlayer 清除）
static float prevFrameX = 0.0f;        // 上一幀開始時的 X（側壁/換道擦撞彈回原 X 用）
// 紅色暗角貼圖（只生成一次，PlayerUnload 釋放）。
static Texture2D dangerVignetteTex = {0};
static bool dangerTexReady = false;
static bool dangerTexFailed = false;
// 斜坡合法抬升門檻：單幀可合法跨越的地面高度差（公尺）。
#define PLAYER_MAX_STEP_UP 0.32f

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

void SetPlayerGroundHeightQuery(PlayerGroundHeightQuery query)
{
    groundHeightQuery = query;
}

float GetPlayerGroundHeight(float x, float viewZ)
{
    float h = groundHeightQuery ? groundHeightQuery(x, viewZ) : 0.0f;
    return isfinite(h) ? h : 0.0f; // 查詢異常值一律回退平面 0，避免角色被吸入地底
}

// 依 (x, viewZ) 查詢地面高度（內部共用同上）。
static float QueryGroundYAt(float x, float viewZ)
{
    return GetPlayerGroundHeight(x, viewZ);
}

// 以腳下前後各 1 公尺高度差估坡度角（上坡為正），再縮小 0.6 倍並限制在 ±9 度，
// 避免傾斜過大讓腳穿入坡面（坡度本身由迎面高度差自然平滑，進入平台交界時亦不突跳）。
static float SlopePitchFor(float x, float viewZ)
{
    float ahead = QueryGroundYAt(x, viewZ - 1.0f);   // 前方（-Z）1 公尺處
    float behind = QueryGroundYAt(x, viewZ + 1.0f);  // 後方（+Z）1 公尺處
    float grade = (ahead - behind) * 0.5f;
    return ClampFloat(atanf(grade) * 57.29578f * 0.6f, -9.0f, 9.0f);
}

// 目前是否在上坡（即時坡度或平滑坡度任一超過 2 度）：上坡不可滑剷的共用判定。
static bool IsPlayerUphill(const Player *player)
{
    if (player == NULL) {
        return false;
    }
    return slopePitchDeg > 2.0f ||
           SlopePitchFor(player->position.x, player->position.z) > 2.0f;
}

// 線性插值：t = 0 回傳 a、t = 1 回傳 b（滑行姿勢與陰影形變以 dt 混合時使用）。
static float LerpFloat(float a, float b, float t)
{
    return a + (b - a) * t;
}

// 取小數部分（道具特效波紋／粒子循環相位用）。
static float FractFloat(float x)
{
    return x - floorf(x);
}

// 清除全部道具計時與特效狀態（InitPlayer／重開時呼叫）。
static void ClearPowerUpsInternal(void)
{
    invincibleTimeLeft = 0.0f;
    magnetTimeLeft = 0.0f;
    energyDrinkTimeLeft = 0.0f;
    examTimeLeft = 0.0f;
    passTimeLeft = 0.0f;
    passCharges = 0;
    prevPassRemaining = 0.0f;
    rampPassHit = false;
    powerAnimTime = 0.0f;
    scholarshipBurstTimeLeft = 0.0f;
    shatterTimeLeft = 0.0f;
    bumpTimeLeft = 0.0f;
    recoilTimeLeft = 0.0f;
    dangerTimeLeft = 0.0f; // 死亡／重開立即清除危機與紅暗角
    dangerAge = 0.0f;
    staggerTimeLeft = 0.0f;
    scrapeGraceTimeLeft = 0.0f;
    wallGraceTimeLeft = 0.0f;
    fatalHitEvent = false;
    scholarshipEvent = false;
    stumbleChasePending = false;
    caughtPending = false;
    playerCaught = false;
    lastChaserNear = false;
    lastChaserOnScreen = false;
}

// 能量飲料倍率（僅供奔跑動畫使用；實際移動速度由 gameplay 的 GameplayProcessRun／game.speed 控制）。
// 優先採用組員統計的 speedMultiplier，本地計時為備援（取較大者，恰為 1.3 或 1.0）。
static float EnergyMultiplierInternal(void)
{
    float gm = GetGameplayItemStats().speedMultiplier;
    float lm = energyDrinkTimeLeft > 0.0f ? 1.3f : 1.0f;
    return gm > lm ? gm : lm;
}

// 嘗試以保護抵擋一次碰撞：學生證免疫優先（不消耗、無特效），其次通行證（消耗 1 次並碎裂）。
static bool AbsorbHitInternal(void)
{
    GameplayItemStats gs = GetGameplayItemStats();
    // 學生證免疫優先（本地或 gameplay 任一來源）：直接抵擋，不消耗通行證、不觸發碎裂，
    // 角色只做短暫彈開回穩反應（bump），不絆倒、不召回教授（未進入 HIT 狀態）。
    if (invincibleTimeLeft > 0.0f || gs.remaining[ITEM_STUDENT_ID] > 0) {
        bumpTimeLeft = 0.30f;
        return true;
    }
    // 本地通行證：消耗次數並碎裂（備援碎裂由本模組繪製），並做受震後仰反應（recoil）。
    if (passCharges > 0 && passTimeLeft > 0.0f) {
        passCharges--;
        if (passCharges <= 0) {
            passCharges = 0;
            passTimeLeft = 0.0f;
        }
        if (!gs.passAvailable) shatterTimeLeft = PLAYER_SHATTER_DURATION;
        recoilTimeLeft = 0.40f;
        return true;
    }
    // gameplay 通行證：剩餘由 GameplayProcessRun 清除且碎裂特效由組員 DrawPassEffects 繪製，
    // 本端不重複畫碎裂，只補角色受震後仰反應。
    if (gs.passAvailable) {
        recoilTimeLeft = 0.40f;
        return true;
    }
    return false;
}

bool TakePlayerRampPassHit(void)
{
    bool hit = rampPassHit;
    rampPassHit = false;
    return hit;
}

// 抵擋傷害仍須退出坡壁。側撞退回上幀位置；正面已無落腳處時找最近的可行跑道。
static void RecoverFromRampWall(Player *player, float wallHeight)
{
    float limit = player->position.y + PLAYER_MAX_STEP_UP;
    int safeLane = -1;
    for (int i = 0; i < LANE_COUNT; i++) {
        if (QueryGroundYAt(LaneX(i), player->position.z) > limit) continue;
        if (safeLane < 0 || fabsf(LaneX(i) - prevFrameX) < fabsf(LaneX(safeLane) - prevFrameX))
            safeLane = i;
    }
    if (safeLane >= 0) {
        player->lane = safeLane;
        player->position.x = QueryGroundYAt(prevFrameX, player->position.z) <= limit
                           ? prevFrameX : LaneX(safeLane);
        currentGroundY = QueryGroundYAt(player->position.x, player->position.z);
    } else {
        // 整幅平台沒有可退的車道，回到表面，避免在平台底下重複撞牆。
        currentGroundY = wallHeight;
        player->position.y = wallHeight;
        verticalVelocity = 0.0f;
    }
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
    if (IsPlayerUphill(player)) {
        return; // 上坡不可滑剷（坡底蓄勢/平地/下坡/平台可滑；空中急墜轉滑行同樣受此限制）
    }
    slideTimeLeft = PLAYER_SLIDE_DURATION;
    slideStartedEvent = true;
    player->size.y = PLAYER_SLIDING_HEIGHT;
    jumpAnticipationLeft = 0.0f;
    if (player->position.y > currentGroundY + 0.001f && verticalVelocity > 0.0f) {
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
    currentGroundY = 0.0f; // 重開時先以平面 0 為準，首幀 Update 依該處 groundY 貼合
    slopePitchDeg = 0.0f;
    playerIdleMenu = false;
    idleAnimTime = 0.0f;
    rigPoseValid = false;
    jumpStartedEvent = false;
    landedEvent = false;
    slideStartedEvent = false;
    ClearPowerUpsInternal(); // 重新開始：立即清除所有增益視覺與計時器（含撲抓狀態）
    InitProfessorChaser(&autoChaser); // 內建教授重置（不在此倒數，首次奔跑幀才生成）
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
    // 地面不再寫死 Y = 0：下方步驟 1 後依目前 (x, z) 查詢 groundY，角色不應留在地面以下。
    if (player->position.y < currentGroundY) {
        player->position.y = currentGroundY;
        verticalVelocity = 0.0f;
    }

    // 新的一幀先清除事件旗標，本幀發生的事件會在各步驟重新設定。
    jumpStartedEvent = false;
    landedEvent = false;
    slideStartedEvent = false;
    scholarshipEvent = false;
    fatalHitEvent = false;
    rampPassHit = false;
    // 本幀開始若處於碰撞反應，先不接受新的操作輸入（計時與物理仍會更新）。
    bool hitWasActive = hitTimeLeft > 0.0f;
    // 斜坡步進驗證用上一幀 X 快照（換道側擦彈回原跑道亦用此快照）。
    prevFrameX = player->position.x;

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

    // 1a. 地面查詢與合法抬升驗證（禁止吸上高台/穿牆）：
    //     prevY（上一幀腳底）對 targetGroundY（本幀查詢）三條件擇一才接受新高度：
    //     (1) 已在表面（wasGroundedPrev）且單幀沿坡高差 <= MAX_STEP_UP（沿坡爬升/下降）；
    //     (2) targetGroundY - prevY <= MAX_STEP_UP（斜坡低端正面入口/小台階）；
    //     (3) 空中且 prevY >= targetGroundY - 0.15（跳起/落下接近或高於表面，如跳上平台頂）。
    //     違法時不更新 groundY：橫移切入（本幀 X 有變化）判側壁擦撞彈回原跑道並觸發危機；
    //     直進撞入（X 未變）判正面狠撞（保護優先消耗，否則致命）。無回呼時 groundY 恆 0 皆合法。
    {
        float prevY = player->position.y;
        float prevGroundY = currentGroundY;
        float targetGroundY = QueryGroundYAt(player->position.x, player->position.z);
        bool wasGroundedPrev = prevY <= prevGroundY + 0.001f && verticalVelocity == 0.0f;
        bool legal = false;
        if (wasGroundedPrev && targetGroundY - prevGroundY <= PLAYER_MAX_STEP_UP) {
            legal = true; // 已在表面沿坡行進（單幀坡差必然小於門檻，下坡亦含在內）
        } else if (targetGroundY - prevY <= PLAYER_MAX_STEP_UP) {
            legal = true; // 低端入口/小台階（爬升量在門檻內）
        } else if (prevY >= targetGroundY - 0.15f) {
            legal = true; // 空中接近/高於表面（跳上平台、落回坡面）
        }
        if (legal) {
            currentGroundY = targetGroundY;
            // 下坡貼地跑步：著地沿坡下降時直接跟隨新高度（單幀落差在坡度率範圍內），
            // 不進入自由落體/下落姿勢；落差過大（陡崖邊）才由重力平滑落下。
            if (wasGroundedPrev && verticalVelocity == 0.0f && prevY > targetGroundY &&
                prevY - targetGroundY <= currentRunSpeed * dt * 0.45f + 0.03f) {
                player->position.y = targetGroundY;
            }
        } else if (GetPlayerPassCharges(player) > 0) {
            // 與障礙物相同：學生證優先，只有實際使用通行證才通知玩法扣除。
            rampPassHit = !IsPlayerInvincible(player);
            AbsorbHitInternal();
            RecoverFromRampWall(player, targetGroundY);
            targetX = LaneX(player->lane);
        } else if (fabsf(player->position.x - prevFrameX) > 0.001f) {
            // 側面撞牆：橫移切進高出腳底 >MAX_STEP_UP 的斜坡側壁/台側面 -> 彈回原跑道並進入危機
            // （彈回由 PlayerTriggerStumbleDanger 統一處理；此處不更新 groundY、不吸上台）。
            PlayerTriggerStumbleDanger(player);
            targetX = LaneX(player->lane);
        } else if (wallGraceTimeLeft > 0.0f) {
            // 通行證剛擋下正面牆的寬限期：維持原地面高度通過牆面，不重複判死。
        } else {
            // 正面狠撞：高台垂直端面/斜坡背面直撞（保護優先，否則直接致命，與危機二次失誤同級）。
            if (AbsorbHitInternal()) {
                wallGraceTimeLeft = 0.40f;
            } else {
                StartDangerCaught(player);
            }
        }
        {
            float slopeAlpha = dt > 0.0f ? 1.0f - expf(-dt / 0.15f) : 0.0f;
            float slopeTarget = SlopePitchFor(player->position.x, player->position.z);
            slopePitchDeg += (slopeTarget - slopePitchDeg) * slopeAlpha;
        }
    }

    // 上坡禁滑：已在滑行中衝進上坡即取消滑行（恢復站立）；平地/下坡/平台滑行不受影響。
    if (slideTimeLeft > 0.0f && IsPlayerUphill(player)) {
        CancelSlide(player);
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
        if (player->position.y <= currentGroundY + 0.001f && jumpAnticipationLeft <= 0.0f) {
            CancelSlide(player);
            jumpAnticipationLeft = PLAYER_JUMP_ANTICIPATION;
            jumpStartedEvent = true;
        }
    }

    // 4. 重力與落地：用本幀起訖速度的平均值移動（等同先扣重力再乘 dt 的梯形積分），
    //    最高點與滯空時間接近理論值、不隨幀率明顯偏差；著地基準改為目前 groundY。
    //    下坡時地面離開腳下會自然進入自由落體（vy 由 0 累積），不會瞬間閃回 0。
    if (player->position.y > currentGroundY + 0.001f || verticalVelocity != 0.0f) {
        float yBefore = player->position.y;
        float vyBefore = verticalVelocity;
        // 空中滑行（Jump-Cancel 後）以雙倍重力急墜，觸地後恢復一般重力接續滑行。
        float gravity = (slideTimeLeft > 0.0f && player->position.y > currentGroundY + 0.001f)
            ? PLAYER_GRAVITY * 2.0f : PLAYER_GRAVITY;
        // 滯空感：接近最高點（|vy| 小）且非急墜時減輕重力，頂點停留稍久（峰高變化 <2 公分）。
        if (slideTimeLeft <= 0.0f && fabsf(verticalVelocity) < 1.5f) {
            gravity *= 0.65f;
        }
        verticalVelocity -= gravity * dt;
        player->position.y += vyBefore * dt - 0.5f * gravity * dt * dt;
        if (player->position.y <= currentGroundY + 0.001f) {
            player->position.y = currentGroundY;
            verticalVelocity = 0.0f;
            if (yBefore > currentGroundY + 0.001f) {
                landedEvent = true;
                // 觸地進入落地緩衝（除非正在滑行，滑行姿勢優先）。
                if (slideTimeLeft <= 0.0f) {
                    landTimeLeft = PLAYER_LAND_DURATION;
                }
            }
        }
    }
    // 4a. 貼坡：著地（vy = 0）且腳下地面高於腳底時直接跟隨上坡（奔跑／滑行一致）；
    //     地面低於腳底則不拉扯，由上方重力平滑落下。
    if (verticalVelocity == 0.0f && player->position.y < currentGroundY) {
        player->position.y = currentGroundY;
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
            if (player->position.y <= currentGroundY + 0.001f && hitTimeLeft <= 0.0f) {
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
    // 6d. 道具計時器：僅在此推進（暫停時 main 不呼叫 UpdatePlayer，全部特效自動凍結）。
    powerAnimTime += dt;
    if (invincibleTimeLeft > 0.0f) { invincibleTimeLeft -= dt; if (invincibleTimeLeft < 0.0f) invincibleTimeLeft = 0.0f; }
    if (magnetTimeLeft > 0.0f) { magnetTimeLeft -= dt; if (magnetTimeLeft < 0.0f) magnetTimeLeft = 0.0f; }
    if (energyDrinkTimeLeft > 0.0f) { energyDrinkTimeLeft -= dt; if (energyDrinkTimeLeft < 0.0f) energyDrinkTimeLeft = 0.0f; }
    if (examTimeLeft > 0.0f) { examTimeLeft -= dt; if (examTimeLeft < 0.0f) examTimeLeft = 0.0f; }
    if (passTimeLeft > 0.0f) {
        passTimeLeft -= dt;
        if (passTimeLeft <= 0.0f) { passTimeLeft = 0.0f; passCharges = 0; } // 到期未用完也清除次數
    }
    {
        // gameplay 通行證消耗偵測：剩餘由 >0.1 秒突然歸零（非自然到期）→ 角色受震後仰反應；
        // 碎裂特效由組員 DrawPassEffects 繪製，本模組不重複畫（本地消耗才由本模組畫備援碎裂）。
        GameplayItemStats gs = GetGameplayItemStats();
        float nowPass = (float)gs.remaining[ITEM_CAMPUS_PASS];
        if (prevPassRemaining > 0.1f && nowPass <= 0.0f) {
            recoilTimeLeft = 0.40f;
        }
        // 坡壁受震已在本幀處理，下一幀不再由時間差重播。
        prevPassRemaining = rampPassHit ? 0.0f : nowPass;
    }
    if (scholarshipBurstTimeLeft > 0.0f) { scholarshipBurstTimeLeft -= dt; if (scholarshipBurstTimeLeft < 0.0f) scholarshipBurstTimeLeft = 0.0f; }
    if (shatterTimeLeft > 0.0f) { shatterTimeLeft -= dt; if (shatterTimeLeft < 0.0f) shatterTimeLeft = 0.0f; }
    if (bumpTimeLeft > 0.0f) { bumpTimeLeft -= dt; if (bumpTimeLeft < 0.0f) bumpTimeLeft = 0.0f; }
    if (recoilTimeLeft > 0.0f) { recoilTimeLeft -= dt; if (recoilTimeLeft < 0.0f) recoilTimeLeft = 0.0f; }
    if (dangerTimeLeft > 0.0f) {
        dangerTimeLeft -= dt;
        dangerAge += dt;
        if (dangerTimeLeft <= 0.0f) {
            dangerTimeLeft = 0.0f;
            dangerAge = 0.0f;
            if (autoChaseEnabled) {
                autoChaser.chaseTimeLeft = 0.0f; // 撐過危機：教授減速退回畫面外（退後分支自動處理）
            }
        }
    }
    if (staggerTimeLeft > 0.0f) { staggerTimeLeft -= dt; if (staggerTimeLeft < 0.0f) staggerTimeLeft = 0.0f; }
    if (scrapeGraceTimeLeft > 0.0f) { scrapeGraceTimeLeft -= dt; if (scrapeGraceTimeLeft < 0.0f) scrapeGraceTimeLeft = 0.0f; }
    if (wallGraceTimeLeft > 0.0f) { wallGraceTimeLeft -= dt; if (wallGraceTimeLeft < 0.0f) wallGraceTimeLeft = 0.0f; }

    // 7. 奔跑動畫週期：僅著地奔跑時推進（滑行、跳躍、落地緩衝與碰撞時暫停擺動），
    //    推進量 = 目前遊戲速度換算的角速度 × dt，與幀率無關、隨速度加快。
    //    DrawPlayer 以 sin(runCycle) 計算左右手腳的前後擺動，暫停時週期不會累加。
    if (hitTimeLeft <= 0.0f && slideTimeLeft <= 0.0f && landTimeLeft <= 0.0f &&
        player->position.y <= currentGroundY + 0.001f && verticalVelocity == 0.0f) {
        runCycle += currentRunSpeed * EnergyMultiplierInternal() * PLAYER_RUN_CYCLE_PER_SPEED * dt; // 能量飲料連動跨步頻率
        // 相位超過一圈多就扣掉，避免長時間遊玩後弧度過大造成精度下降。
        while (runCycle > 6.2831855f) {
            runCycle -= 6.2831855f;
        }
    }
    // 空中計時：離地（高於 groundY）時以 dt 累加（供 BuildTargetPose 的手腳平衡微抖相位），著地歸零。
    if (player->position.y > currentGroundY + 0.001f) {
        airTime += dt;
    } else {
        airTime = 0.0f;
    }

    // 8. 全關節平滑：依目前狀態建構目標姿勢後，以指數平滑（tau 約 0.04 秒，
    //    約 0.12 秒達 95%）從目前實際姿勢趨近四肢／骨盆／胸腔全部角度，
    //    因此滑行起身、落地接奔跑、跳躍收腿皆順暢展開，絕無一幀瞬移站直。
    UpdateRigPoseSmoothing(player, dt);

    // 道具測試快捷鍵（正式拾取走 gameplay）：1 學生證、2 磁鐵、3 能量、4 考卷、5 通行證、6 獎學金、K 絆倒觸發追逐。
    // 本函式僅在 GAME_RUNNING 被 main 呼叫，暫停時不偵測、特效凍結。
    if (IsKeyPressed(KEY_ONE)) ApplyPlayerPowerUp(player, PLAYER_POWERUP_STUDENT_ID);
    if (IsKeyPressed(KEY_TWO)) ApplyPlayerPowerUp(player, PLAYER_POWERUP_MAGNET);
    if (IsKeyPressed(KEY_THREE)) ApplyPlayerPowerUp(player, PLAYER_POWERUP_ENERGY);
    if (IsKeyPressed(KEY_FOUR)) ApplyPlayerPowerUp(player, PLAYER_POWERUP_EXAM);
    if (IsKeyPressed(KEY_FIVE)) ApplyPlayerPowerUp(player, PLAYER_POWERUP_PASS);
    if (IsKeyPressed(KEY_SIX)) ApplyPlayerPowerUp(player, PLAYER_POWERUP_SCHOLARSHIP);
    if (IsKeyPressed(KEY_K)) PlayerTriggerStumble(player);
    // 內建追逐教授：首次 UpdatePlayer（進入奔跑首幀）才生成並開始 4.5 秒緊追（不在 InitPlayer 倒數）。
    if (autoChaseEnabled) {
        UpdateProfessorChaser(&autoChaser, player, dt);
    }
}
void UpdatePlayerInGame(Game *game, float dt)
{
    if (game == NULL) {
        return;
    }
    // 僅在 GAME_RUNNING 接收操作；GAME_MENU 只推進待機呼吸相位與姿勢平滑（教授不生成、
    // 開局 4.5 秒倒數不啟動），GAME_PAUSED／GAME_OVER 皆不更新以完全凍結，
    // 並清除事件旗標，避免暫停期間誤播「剛跳起／剛落地」的音效。
    playerIdleMenu = game->state == GAME_MENU;
    if (game->state == GAME_MENU) {
        if (dt > 0.0f) {
            idleAnimTime += dt;
        }
        UpdateRigPoseSmoothing(&game->player, dt);
        jumpStartedEvent = false;
        landedEvent = false;
        slideStartedEvent = false;
        return;
    }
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
    return player != NULL && (player->position.y > currentGroundY + 0.001f || verticalVelocity > 0.0f);
}

bool IsPlayerRising(const Player *player)
{
    return player != NULL && verticalVelocity > 0.0f;
}

bool IsPlayerFalling(const Player *player)
{
    return player != NULL && player->position.y > currentGroundY + 0.001f && verticalVelocity <= 0.0f;
}

bool IsPlayerLanding(const Player *player)
{
    // 緩衝期間若被起跳的垂直速度帶離地面，或已被滑行／碰撞接管，則不算 Landing。
    return player != NULL && landTimeLeft > 0.0f &&
           player->position.y <= currentGroundY + 0.001f && verticalVelocity == 0.0f &&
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
    return player != NULL && player->position.y <= currentGroundY + 0.001f && verticalVelocity <= 0.0f;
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

// 致命跌倒起手：退出滑行（碰撞盒恢復站立高度）並開始後仰閃爍反應計時。
static void StartFatalFall(Player *player)
{
    CancelSlide(player);
    landTimeLeft = 0.0f;
    jumpAnticipationLeft = 0.0f;
    hitTimeLeft = PLAYER_HIT_DURATION;
}

// 撲抓致命入口（危機二次失誤／追逐者在畫面中輕擦／正面牆）：清危機、亮被抓與致命旗標並跌倒。
static void StartDangerCaught(Player *player)
{
    dangerTimeLeft = 0.0f;
    dangerAge = 0.0f;
    playerCaught = true;
    fatalHitEvent = true;
    caughtPending = true;
    StartFatalFall(player);
}

void TriggerPlayerHit(Player *player)
{
    if (player == NULL) {
        return;
    }
    // 保護優先：學生證免疫直接無效；通行證消耗 1 次並碎裂（學生證優先、不消耗通行證）。
    if (AbsorbHitInternal()) {
        return; // 危機中被保護抵擋：不被抓、危機計時維持（撐過剩餘秒數自然解除）
    }
    // 正面狠撞（gameplay 致命分類）與危機中再碰：直接判定被抓（教授撲抓動畫由 caughtPending／致命上升沿接續；
    // 追逐者在畫面外時由跑入到達才呈現撲抓姿勢，旗標則在本幀即亮起供 main 結算）。
    StartDangerCaught(player);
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
    ClearPowerUpsInternal(); // 重置動畫時一併清除道具增益與特效（死亡／重開流程）
    InitProfessorChaser(&autoChaser);
}

// ---- 道具系統公開介面（計時與特效由本模組維護，結算由 gameplay 依查詢結果處理）----

void ApplyPlayerPowerUp(Player *player, PlayerPowerUp type)
{
    if (player == NULL) {
        return;
    }
    switch (type) {
        case PLAYER_POWERUP_STUDENT_ID:
            invincibleTimeLeft = PLAYER_ID_DURATION;
            break;
        case PLAYER_POWERUP_MAGNET:
            magnetTimeLeft = PLAYER_MAGNET_DURATION;
            break;
        case PLAYER_POWERUP_ENERGY:
            energyDrinkTimeLeft = PLAYER_ENERGY_DURATION;
            break;
        case PLAYER_POWERUP_EXAM:
            examTimeLeft = PLAYER_EXAM_DURATION;
            break;
        case PLAYER_POWERUP_PASS:
            passTimeLeft = PLAYER_PASS_DURATION;
            passCharges = 1;
            break;
        case PLAYER_POWERUP_SCHOLARSHIP:
            scholarshipBurstTimeLeft = PLAYER_BURST_DURATION;
            scholarshipEvent = true;
            break;
        default:
            break;
    }
}

void ClearPlayerPowerUps(Player *player)
{
    if (player == NULL) {
        return;
    }
    ClearPowerUpsInternal();
}

bool IsPlayerInvincible(const Player *player)
{
    GameplayItemStats gs;
    if (player == NULL) {
        return false;
    }
    gs = GetGameplayItemStats();
    return invincibleTimeLeft > 0.0f || gs.remaining[ITEM_STUDENT_ID] > 0;
}

bool IsPlayerMagnetActive(const Player *player)
{
    GameplayItemStats gs;
    if (player == NULL) {
        return false;
    }
    gs = GetGameplayItemStats();
    return magnetTimeLeft > 0.0f || gs.remaining[ITEM_CREDIT_MAGNET] > 0;
}

float GetPlayerEnergyMultiplier(const Player *player)
{
    if (player == NULL) {
        return 1.0f;
    }
    return EnergyMultiplierInternal();
}

bool IsPlayerScoreDoubled(const Player *player)
{
    GameplayItemStats gs;
    if (player == NULL) {
        return false;
    }
    gs = GetGameplayItemStats();
    return examTimeLeft > 0.0f || gs.remaining[ITEM_PERFECT_EXAM] > 0;
}

int GetPlayerPassCharges(const Player *player)
{
    if (player == NULL) {
        return 0;
    }
    if (passTimeLeft > 0.0f) {
        return passCharges;
    }
    return GetGameplayItemStats().passAvailable ? 1 : 0;
}

float GetPlayerPowerUpTimeLeft(PlayerPowerUp type, const Player *player)
{
    if (player == NULL) {
        return 0.0f;
    }
    {
        GameplayItemStats gs = GetGameplayItemStats();
        float local = 0.0f;
        float remote = 0.0f;
        switch (type) {
            case PLAYER_POWERUP_STUDENT_ID: local = invincibleTimeLeft; remote = (float)gs.remaining[ITEM_STUDENT_ID]; break;
            case PLAYER_POWERUP_MAGNET: local = magnetTimeLeft; remote = (float)gs.remaining[ITEM_CREDIT_MAGNET]; break;
            case PLAYER_POWERUP_ENERGY: local = energyDrinkTimeLeft; remote = (float)gs.remaining[ITEM_ENERGY_DRINK]; break;
            case PLAYER_POWERUP_EXAM: local = examTimeLeft; remote = (float)gs.remaining[ITEM_PERFECT_EXAM]; break;
            case PLAYER_POWERUP_PASS: local = passTimeLeft; remote = (float)gs.remaining[ITEM_CAMPUS_PASS]; break;
            default: return 0.0f;
        }
        return local > remote ? local : remote; // 雙來源取較大剩餘（正式流程以 gameplay 為準）
    }
}

bool WasPlayerScholarshipTriggered(const Player *player)
{
    return player != NULL && scholarshipEvent;
}

bool PlayerAbsorbsHit(Player *player)
{
    if (player == NULL) {
        return false;
    }
    return AbsorbHitInternal();
}

void PlayerNotifyShieldBlock(Player *player)
{
    if (player == NULL) {
        return;
    }
    // 保護已由 gameplay 消耗：學生證呈現彈開回穩，否則視為通行證呈現受震後仰（不再次消耗）。
    if (IsPlayerInvincible(player)) {
        bumpTimeLeft = 0.30f;
    } else {
        recoilTimeLeft = 0.40f;
    }
}

void PlayerTriggerStumbleDanger(Player *player)
{
    if (player == NULL) {
        return;
    }
    // 保護優先：學生證免疫（彈開回穩）＞ 通行證（消耗碎裂＋受震後仰）；皆不進入危機、不被抓。
    if (AbsorbHitInternal()) {
        return;
    }
    // 換道側擦彈回：退回變更前跑道（跨多幀換道時 prevLaneFrame 已是目標跑道，改以目標方向反推來源跑道）
    // 並回到上一幀 X，之後由換道平滑移動自然退回來源跑道中心（被抓分支同樣先彈回再跌倒）。
    if (fabsf(player->position.x - (float)LaneX(player->lane)) > 0.001f) {
        float targetXNow = (float)LaneX(player->lane);
        int originLane = player->lane + (targetXNow > player->position.x ? -1 : 1);
        if (originLane < 0) originLane = 0;
        if (originLane > LANE_COUNT - 1) originLane = LANE_COUNT - 1;
        player->lane = originLane;
        player->position.x = prevFrameX;
    }
    if (dangerTimeLeft > 0.0f) {
        // 危機中再次碰撞：教授撲抓致命（跌倒姿勢＋致命事件旗標，教授緊追動畫由 caughtPending 接續）。
        StartDangerCaught(player);
        return;
    }
    if (lastChaserOnScreen) {
        // 追逐者已在畫面中（開局緊追等）：第一次輕擦就直接被抓，不必等第二次。
        StartDangerCaught(player);
        return;
    }
    // 首次輕擦：進入危機 5.5 秒，教授由畫面外跑入緊追；踉蹌視覺不鎖任何操作輸入。
    dangerTimeLeft = 5.5f;
    dangerAge = 0.0f;
    staggerTimeLeft = 0.45f;
    scrapeGraceTimeLeft = 0.35f;
    // 跳躍擦頂脫離緩衝：空中輕擦時給一點向上速度，避免卡進低矮障礙盒。
    if ((IsPlayerJumping(player) || IsPlayerFalling(player)) && verticalVelocity < 2.5f) {
        verticalVelocity = 2.5f;
    }
    stumbleChasePending = true;
}

void PlayerTriggerStumble(Player *player)
{
    // 相容舊介面（含鍵盤 K 測試）：等同手動觸發一次危機狀態（無保護時）。
    PlayerTriggerStumbleDanger(player);
}

bool IsPlayerInDanger(const Player *player)
{
    return player != NULL && dangerTimeLeft > 0.0f;
}

bool PlayerIsChaserOnScreen(const Player *player)
{
    return player != NULL && lastChaserOnScreen;
}

float GetPlayerDangerTimeLeft(const Player *player)
{
    return player != NULL ? dangerTimeLeft : 0.0f;
}

Vector2 PlayerGetDangerShakeOffset(const Player *player)
{
    Vector2 offset = {0.0f, 0.0f};
    float decay;
    if (player == NULL || dangerTimeLeft <= 0.0f || dangerAge > 0.55f) {
        return offset;
    }
    // 觸發瞬間明顯微晃：正弦衰減（振幅約 ±0.07／0.10 公尺、約 0.5 秒收斂），純視覺平移不改視角。
    decay = expf(-dangerAge * 8.0f);
    offset.x = sinf(dangerAge * 72.0f) * 0.070f * decay;
    offset.y = sinf(dangerAge * 58.0f) * 0.100f * decay;
    return offset;
}

bool PlayerIsInScrapeGrace(const Player *player)
{
    return player != NULL && scrapeGraceTimeLeft > 0.0f;
}

bool WasPlayerFatalHit(const Player *player)
{
    return player != NULL && fatalHitEvent;
}

PlayerHitClass PlayerClassifyObstacleHit(const Player *player, const BoundingBox *currentBox,
                                         const BoundingBox *previousBox, const BoundingBox *obstacleBox)
{
    BoundingBox cur;
    float overlapX;
    float overlapY;
    float obsW;
    float ratio;
    bool laneChanging;
    bool airborne;
    if (player == NULL || obstacleBox == NULL) {
        return PLAYER_HIT_FATAL;
    }
    cur = currentBox != NULL ? *currentBox : PlayerBounds(player);
    overlapX = fminf(cur.max.x, obstacleBox->max.x) - fmaxf(cur.min.x, obstacleBox->min.x);
    if (overlapX < 0.0f) overlapX = 0.0f;
    overlapY = fminf(cur.max.y, obstacleBox->max.y) - fmaxf(cur.min.y, obstacleBox->min.y);
    if (overlapY < 0.0f) overlapY = 0.0f;
    obsW = obstacleBox->max.x - obstacleBox->min.x;
    ratio = obsW > 0.0f ? overlapX / obsW : 1.0f;
    airborne = IsPlayerJumping(player) || IsPlayerFalling(player);
    if (previousBox != NULL) {
        // 進入面別判定（里程座標：Z 為前進方向，障礙前臉為 min.z 面）：
        bool enteredFront = previousBox->max.z <= obstacleBox->min.z + 0.001f && cur.max.z > obstacleBox->min.z;
        bool enteredSide = (previousBox->max.x <= obstacleBox->min.x + 0.001f && cur.max.x > obstacleBox->min.x) ||
                           (previousBox->min.x >= obstacleBox->max.x - 0.001f && cur.min.x < obstacleBox->max.x);
        bool enteredTop = previousBox->min.y >= obstacleBox->max.y - 0.001f && cur.min.y < obstacleBox->max.y;
        if (enteredTop && overlapY < 0.45f) {
            return PLAYER_HIT_LIGHT; // 落上頂緣輕擦
        }
        if (enteredFront && overlapX >= 0.20f && overlapY > 0.20f) {
            return PLAYER_HIT_FATAL; // 正面直撞前臉（實質寬度/高度重疊）：直接被抓
        }
        if (enteredSide && !enteredFront) {
            return PLAYER_HIT_LIGHT; // 換道切入側臉/側緣：側擦進入危機
        }
        if (enteredFront) {
            return PLAYER_HIT_LIGHT; // 僅前角輕擦（X 重疊不足 0.20）
        }
        // 已在重疊中（上一段已三軸重疊、本段無新進入面）：以主導運動軸判定。
        {
            bool prevOverlap = previousBox->max.x > obstacleBox->min.x && previousBox->min.x < obstacleBox->max.x &&
                               previousBox->max.z > obstacleBox->min.z && previousBox->min.z < obstacleBox->max.z &&
                               previousBox->min.y < obstacleBox->max.y && previousBox->max.y > obstacleBox->min.y;
            if (prevOverlap) {
                float dzMove = cur.max.z - previousBox->max.z;
                float dxMove = fabsf(((cur.min.x + cur.max.x) - (previousBox->min.x + previousBox->max.x)) * 0.5f);
                float dyMove = cur.min.y - previousBox->min.y;
                if (dzMove > 0.001f && dzMove >= dxMove && dzMove >= -dyMove &&
                    overlapX >= 0.20f && overlapY > 0.20f) {
                    return PLAYER_HIT_FATAL; // 已在障礙縱深內仍向前壓入前臉：正面狠撞
                }
                if (dyMove < -0.001f && -dyMove > dzMove && -dyMove > dxMove && overlapY < 0.45f) {
                    return PLAYER_HIT_LIGHT; // 向下落上頂緣
                }
            }
        }
    }
    // 跳躍擦頂（備援）：腳底位於障礙頂部 0.45m 帶內且縱向淺重疊才算擦頂；
    // 腳底在頂帶以下迎面撞入前臉者不適用（由上方進入面別/穿透比判定狠撞）。
    if (airborne && overlapY > 0.0f && overlapY < 0.45f && cur.min.y > obstacleBox->max.y - 0.45f) {
        return PLAYER_HIT_LIGHT;
    }
    // 無上一幀資訊或已在重疊中：以穿透比備援（換道中 <=60% 輕擦；穩定深撞 >55% 狠撞）。
    laneChanging = false;
    if (previousBox != NULL) {
        float curCx = (cur.min.x + cur.max.x) * 0.5f;
        float prevCx = (previousBox->min.x + previousBox->max.x) * 0.5f;
        if (fabsf(curCx - prevCx) > 0.02f) {
            laneChanging = true;
        }
    }
    if (fabsf(player->position.x - (float)LaneX(player->lane)) > 0.05f) {
        laneChanging = true;
    }
    if (laneChanging && ratio <= 0.60f) {
        return PLAYER_HIT_LIGHT;
    }
    if (ratio <= 0.55f) {
        return PLAYER_HIT_LIGHT;
    }
    return PLAYER_HIT_FATAL;
}

// 紅色暗角貼圖：中央 r<0.35 全透明，向外 smoothstep 漸層至 (215,25,25) 半透明紅（只建一次）。
static void EnsureDangerVignetteTexture(void)
{
    Image img;
    int x;
    int y;
    if (dangerTexReady || dangerTexFailed) {
        return;
    }
    img = GenImageColor(256, 256, (Color){215, 25, 25, 0});
    if (img.data == NULL || img.width != 256 || img.height != 256 || img.format != PIXELFORMAT_UNCOMPRESSED_R8G8B8A8) {
        UnloadImage(img);
        dangerTexFailed = true;
        return;
    }
    for (y = 0; y < 256; y++) {
        for (x = 0; x < 256; x++) {
            float dx = ((float)x - 127.5f) / 127.5f;
            float dy = ((float)y - 127.5f) / 127.5f;
            float r = sqrtf(dx * dx + dy * dy);
            float t = ClampFloat((r - 0.35f) / 0.60f, 0.0f, 1.0f);
            float smooth = t * t * (3.0f - 2.0f * t);
            unsigned char *px = (unsigned char *)img.data + (y * 256 + x) * 4;
            px[0] = 215;
            px[1] = 25;
            px[2] = 25;
            px[3] = (unsigned char)(smooth * 255.0f);
        }
    }
    dangerVignetteTex = LoadTextureFromImage(img);
    UnloadImage(img);
    if (dangerVignetteTex.id > 0) {
        dangerTexReady = true;
    } else {
        dangerTexFailed = true;
    }
}

void PlayerDrawDangerOverlay(const Player *player)
{
    float alpha;
    float pulse;
    Rectangle src = {0.0f, 0.0f, 256.0f, 256.0f};
    Rectangle dst;
    if (player == NULL || dangerTimeLeft <= 0.0f) {
        return;
    }
    EnsureDangerVignetteTexture();
    if (!dangerTexReady) {
        return;
    }
    // 透明度曲線：觸發初 0.15 秒明顯（0.42→0.24）→ 危機期間呼吸脈衝 0.16~0.26 → 最後 1 秒平滑淡出。
    if (dangerAge < 0.15f) {
        float t = ClampFloat(dangerAge / 0.15f, 0.0f, 1.0f);
        float smooth = t * t * (3.0f - 2.0f * t);
        alpha = 0.42f + (0.24f - 0.42f) * smooth;
    } else if (dangerTimeLeft < 1.0f) {
        float t = ClampFloat(dangerTimeLeft, 0.0f, 1.0f);
        alpha = 0.21f * t * t * (3.0f - 2.0f * t);
    } else {
        pulse = 0.5f + 0.5f * sinf(dangerAge * 4.0f);
        alpha = 0.16f + 0.10f * pulse;
    }
    dst = (Rectangle){0.0f, 0.0f, (float)GetScreenWidth(), (float)GetScreenHeight()};
    DrawTexturePro(dangerVignetteTex, src, dst, (Vector2){0.0f, 0.0f}, 0.0f,
                   Fade((Color){255, 255, 255, 255}, alpha));
}

void PlayerUnload(void)
{
    if (dangerTexReady) {
        UnloadTexture(dangerVignetteTex);
        dangerVignetteTex = (Texture2D){0};
        dangerTexReady = false;
    }
}

bool IsPlayerCaught(const Player *player)
{
    return player != NULL && playerCaught;
}

void SetProfessorAutoChaseEnabled(bool enabled)
{
    autoChaseEnabled = enabled;
    if (!enabled) {
        autoChaser.visible = false;
        lastChaserNear = false;
    }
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

// ---- 烘焙快取網格繪製（效能核心）----
// 原生 DrawSphere／DrawCapsule／DrawCylinderEx 每呼叫一次就生成並上傳一次 Mesh，
// 學生＋追逐者合計約六千個圖元／幀時造成明顯卡頓（實測約 13 FPS）。
// 模型建構全在固定局部座標（姿勢變化只經矩陣堆疊，不烘進頂點），故每幀呼叫順序與
// 座標完全重複：依呼叫序快取「局部座標已烘焙」的 Mesh（每槽只生成一次並 UploadMesh），
// 之後每幀僅 DrawMesh 重用——與原生路徑相同的堆疊套用方式，巢狀節點下位置正確。
// alpha < 255 的特效圖元（陰影／波紋／星光等，數量少）仍回退原生呼叫，確保透明混色正確。
static Material primMaterial;
static bool primMaterialReady = false;
static const Matrix primIdentity = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                    0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
static Mesh studentPrimCache[4096];
static Mesh chaserPrimCache[4096];
static int primStream = 0; // 0 學生（DrawPlayer 重置）、1 追逐者（DrawProfessorChaser 重置）
static int primIndex[2] = {0, 0};

static Material PrimGetMaterial(Color color)
{
    if (!primMaterialReady) {
        primMaterial = LoadMaterialDefault();
        primMaterialReady = true;
    }
    primMaterial.maps[MATERIAL_MAP_DIFFUSE].color = color;
    return primMaterial;
}

static Mesh *PrimNextSlot(void)
{
    int idx = primIndex[primStream]++;
    if (idx < 0 || idx >= 4096) return NULL;
    return primStream == 1 ? &chaserPrimCache[idx] : &studentPrimCache[idx];
}

// 與方向 dir 垂直的單位基底（u、v）：供圓柱／膠囊側面頂點計算（純座標運算，不經矩陣堆疊組合）。
static void PrimBasis(Vector3 dir, Vector3 *outU, Vector3 *outV)
{
    Vector3 helper;
    float len;
    if (fabsf(dir.y) < 0.9f) {
        helper = (Vector3){0.0f, 1.0f, 0.0f};
    } else {
        helper = (Vector3){1.0f, 0.0f, 0.0f};
    }
    outU->x = dir.y * helper.z - dir.z * helper.y;
    outU->y = dir.z * helper.x - dir.x * helper.z;
    outU->z = dir.x * helper.y - dir.y * helper.x;
    len = sqrtf(outU->x * outU->x + outU->y * outU->y + outU->z * outU->z);
    if (len < 0.000001f) {
        *outU = (Vector3){1.0f, 0.0f, 0.0f};
    } else {
        outU->x /= len;
        outU->y /= len;
        outU->z /= len;
    }
    outV->x = dir.y * outU->z - dir.z * outU->y;
    outV->y = dir.z * outU->x - dir.x * outU->z;
    outV->z = dir.x * outU->y - dir.y * outU->x;
}

// 旋轉體生成器：沿 startPos + dir*axial 的輪廓點繞軸旋轉，烘焙成索引網格（頂點共用，只生成一次）。
static Mesh PrimBuildRevolve(Vector3 startPos, Vector3 dir, const float *axial, const float *rad, int profileCount, int sides)
{
    Vector3 bu;
    Vector3 bv;
    Mesh mesh = {0};
    int vertCount = profileCount * sides;
    int idxCount = (profileCount - 1) * sides * 6;
    int i;
    int j;
    int k = 0;
    mesh.vertices = (float *)malloc(sizeof(float) * 3 * (unsigned int)vertCount);
    mesh.normals = (float *)malloc(sizeof(float) * 3 * (unsigned int)vertCount);
    mesh.colors = (unsigned char *)malloc(sizeof(unsigned char) * 4 * (unsigned int)vertCount);
    mesh.indices = (unsigned short *)malloc(sizeof(unsigned short) * (unsigned int)idxCount);
    if (!mesh.vertices || !mesh.normals || !mesh.colors || !mesh.indices) {
        free(mesh.vertices);
        free(mesh.normals);
        free(mesh.colors);
        free(mesh.indices);
        mesh = (Mesh){0};
        return mesh;
    }
    PrimBasis(dir, &bu, &bv);
    for (i = 0; i < profileCount; i++) {
        for (j = 0; j < sides; j++) {
            float a = 6.2831853f * (float)j / (float)sides;
            float c = cosf(a);
            float s = sinf(a);
            int vi = i * sides + j;
            mesh.vertices[vi * 3] = startPos.x + dir.x * axial[i] + (bu.x * c + bv.x * s) * rad[i];
            mesh.vertices[vi * 3 + 1] = startPos.y + dir.y * axial[i] + (bu.y * c + bv.y * s) * rad[i];
            mesh.vertices[vi * 3 + 2] = startPos.z + dir.z * axial[i] + (bu.z * c + bv.z * s) * rad[i];
            mesh.normals[vi * 3] = bu.x * c + bv.x * s;
            mesh.normals[vi * 3 + 1] = bu.y * c + bv.y * s;
            mesh.normals[vi * 3 + 2] = bu.z * c + bv.z * s;
            mesh.colors[vi * 4] = 255;
            mesh.colors[vi * 4 + 1] = 255;
            mesh.colors[vi * 4 + 2] = 255;
            mesh.colors[vi * 4 + 3] = 255;
        }
    }
    for (i = 0; i + 1 < profileCount; i++) {
        for (j = 0; j < sides; j++) {
            int jw = (j + 1) % sides;
            unsigned short a = (unsigned short)(i * sides + j);
            unsigned short b = (unsigned short)(i * sides + jw);
            unsigned short c = (unsigned short)((i + 1) * sides + jw);
            unsigned short d = (unsigned short)((i + 1) * sides + j);
            mesh.indices[k++] = a;
            mesh.indices[k++] = b;
            mesh.indices[k++] = c;
            mesh.indices[k++] = a;
            mesh.indices[k++] = c;
            mesh.indices[k++] = d;
        }
    }
    mesh.vertexCount = vertCount;
    mesh.triangleCount = idxCount / 3;
    UploadMesh(&mesh, false);
    return mesh;
}

static void DrawCachedSphereEx(Vector3 center, float radius, int rings, int slices, Color color)
{
    Mesh *slot;
    int i;
    if (radius <= 0.0f) return;
    if (color.a < 255) { // 透明圖元回退原生繪製（混色正確，數量少）
        DrawSphereEx(center, radius, rings, slices, color);
        return;
    }
    if (rings < 1) rings = 1;
    if (rings > 16) rings = 16;
    if (slices < 3) slices = 3;
    if (slices > 20) slices = 20;
    slot = PrimNextSlot();
    if (slot == NULL) {
        DrawSphereEx(center, radius, rings, slices, color);
        return;
    }
    if (slot->vertexCount <= 0) {
        float axial[17];
        float rad[17];
        Vector3 startPos = {center.x, center.y - radius, center.z};
        for (i = 0; i <= rings; i++) {
            float lat = -1.5707963f + 3.14159265f * (float)i / (float)rings;
            axial[i] = radius * (sinf(lat) + 1.0f);
            rad[i] = radius * cosf(lat);
        }
        *slot = PrimBuildRevolve(startPos, (Vector3){0.0f, 1.0f, 0.0f}, axial, rad, rings + 1, slices);
    }
    DrawMesh(*slot, PrimGetMaterial(color), primIdentity);
}

static void DrawCachedSphere(Vector3 center, float radius, Color color)
{
    DrawCachedSphereEx(center, radius, 8, 8, color);
}

// 兩點間錐度圓柱：輪廓 (axial, radius) = (0,0) 端蓋→(0,r1)→(len,r2)→(len,0) 端蓋，烘焙快取。
static void DrawCachedCylinderBetween(Vector3 startPos, Vector3 endPos,
                                      float startRadius, float endRadius, int sides, Color color)
{
    Vector3 dir = {endPos.x - startPos.x, endPos.y - startPos.y, endPos.z - startPos.z};
    float length = sqrtf(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    Mesh *slot;
    if (length < 0.000001f || startRadius <= 0.0f || endRadius <= 0.0f) return;
    if (color.a < 255) { // 透明圖元回退原生繪製（混色正確，數量少）
        DrawCylinderEx(startPos, endPos, startRadius, endRadius, sides, color);
        return;
    }
    if (sides < 3) sides = 3;
    if (sides > 20) sides = 20;
    dir.x /= length;
    dir.y /= length;
    dir.z /= length;
    slot = PrimNextSlot();
    if (slot == NULL) {
        DrawCylinderEx(startPos, endPos, startRadius, endRadius, sides, color);
        return;
    }
    if (slot->vertexCount <= 0) {
        float axial[4] = {0.0f, 0.0f, length, length};
        float rad[4] = {0.0f, startRadius, endRadius, 0.0f};
        *slot = PrimBuildRevolve(startPos, dir, axial, rad, 4, sides);
    }
    DrawMesh(*slot, PrimGetMaterial(color), primIdentity);
}

static void DrawCachedCylinderEx(Vector3 startPos, Vector3 endPos, float startRadius, float endRadius, int sides, Color color)
{
    DrawCachedCylinderBetween(startPos, endPos, startRadius, endRadius, sides, color);
}

static void DrawCachedCylinder(Vector3 position, float radiusTop, float radiusBottom, float height, int sides, Color color)
{
    float half = height * 0.5f;
    DrawCachedCylinderBetween((Vector3){position.x, position.y - half, position.z},
                              (Vector3){position.x, position.y + half, position.z},
                              radiusBottom, radiusTop, sides, color);
}

static void DrawCachedCapsule(Vector3 startPos, Vector3 endPos, float radius, int rings, int slices, Color color)
{
    Vector3 dir = {endPos.x - startPos.x, endPos.y - startPos.y, endPos.z - startPos.z};
    float length = sqrtf(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    Mesh *slot;
    if (radius <= 0.0f || length < 0.000001f) return;
    if (color.a < 255) { // 透明圖元回退原生繪製（混色正確，數量少）
        DrawCapsule(startPos, endPos, radius, rings, slices, color);
        return;
    }
    if (rings < 1) rings = 1;
    if (rings > 16) rings = 16;
    if (slices < 3) slices = 3;
    if (slices > 20) slices = 20;
    if (radius <= 0.012f) { // 微型膠囊：只畫圓柱段（端點埋在表面下，與原快速路徑相同外觀）
        DrawCachedCylinderBetween(startPos, endPos, radius, radius, 6, color);
        return;
    }
    dir.x /= length;
    dir.y /= length;
    dir.z /= length;
    slot = PrimNextSlot();
    if (slot == NULL) {
        DrawCapsule(startPos, endPos, radius, rings, slices, color);
        return;
    }
    if (slot->vertexCount <= 0) {
        float axial[36];
        float rad[36];
        int pc = 0;
        int s;
        Vector3 origin = {startPos.x - dir.x * radius, startPos.y - dir.y * radius, startPos.z - dir.z * radius};
        for (s = 0; s <= rings; s++) { // 起端半球：tip(axial0) → 赤道(axial=radius)
            float t = (float)s / (float)rings;
            float half = 1.5707963f * t;
            axial[pc] = radius * (1.0f - cosf(half));
            rad[pc] = radius * sinf(half);
            pc++;
        }
        axial[pc] = radius + length;
        rad[pc] = radius;
        pc++;
        for (s = 1; s <= rings; s++) { // 末端半球：赤道 → tip
            float t = (float)s / (float)rings;
            float half = 1.5707963f * t;
            axial[pc] = radius + length + radius * sinf(half);
            rad[pc] = radius * cosf(half);
            pc++;
        }
        *slot = PrimBuildRevolve(origin, dir, axial, rad, pc, slices);
    }
    DrawMesh(*slot, PrimGetMaterial(color), primIdentity);
}

#define DrawSphere DrawCachedSphere
#define DrawSphereEx DrawCachedSphereEx
#define DrawCapsule DrawCachedCapsule
#define DrawCylinderEx DrawCachedCylinderEx
#define DrawCylinder DrawCachedCylinder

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
            DrawCapsule((Vector3){cosf(a) * 0.045f, -0.04f, sinf(a) * 0.045f},
                        (Vector3){cosf(a) * 0.043f, -0.19f, sinf(a) * 0.043f},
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
                            (Vector3){cosf(a2) * 0.054f, yy, sinf(a2) * 0.062f},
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
    {
        // 視覺反應疊加（不影響碰撞判定，以剩餘時間衰減）：
        // 坡度傾斜（上坡前傾、下坡後收）；通行證受震後仰最大、學生證彈開回穩次之；
        // 獎學金拾取輕快躍動僅著地時加小跳，避免干擾跳躍弧線。
        float reactionPitch = -slopePitchDeg +
            (recoilTimeLeft / 0.40f) * 10.0f + (bumpTimeLeft / 0.30f) * 6.0f;
        float celebrateHop = 0.0f;
        if (scholarshipBurstTimeLeft > 0.0f && base.y <= currentGroundY + 0.001f) {
            float prog = 1.0f - scholarshipBurstTimeLeft / PLAYER_BURST_DURATION;
            celebrateHop = sinf(prog * 3.14159265f) * 0.07f;
        }
        rlTranslatef(base.x, base.y + celebrateHop, base.z + pose->rootBackOffset); // HIT 跌倒時根節點後移，不伸入障礙盒
        rlRotatef(reactionPitch, 1.0f, 0.0f, 0.0f);
        if (staggerTimeLeft > 0.0f) {
            // 危機踉蹌：衰減側搖（純視覺，不鎖輸入、不改判定）。
            float staggerCurve = staggerTimeLeft / 0.45f;
            float staggerAge = 0.45f - staggerTimeLeft;
            rlRotatef(sinf(staggerAge * 28.0f) * 6.0f * staggerCurve, 0.0f, 0.0f, 1.0f);
        }
    }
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

    // 碰撞反應（跌倒＋暈眩三段）：撞擊後仰揮臂 -> 向後跌坐躺平 -> 暈眩搖頭，紅色閃爍。
    // 全程根節點後移遠離障礙（rootBackOffset），雙腳不再伸入障礙盒；姿勢由 hitT 包絡連續演進。
    if (IsPlayerHit(player)) {
        bool flash = ((int)(hitTimeLeft / 0.12f) % 2) == 0;
        float hitT = ClampFloat((PLAYER_HIT_DURATION - hitTimeLeft) / PLAYER_HIT_DURATION, 0.0f, 1.0f);
        float fx = ClampFloat((hitT - 0.10f) / 0.45f, 0.0f, 1.0f);
        float fall = fx * fx * (3.0f - 2.0f * fx); // 平滑跌倒包絡（衝擊後逐漸躺平）
        float flail = sinf(hitT * 25.0f) * (1.0f - hitT); // 初期揮臂亂擺（逐漸衰減）
        pose->pelvisHeight = LerpFloat(0.88f, 0.42f, fall);
        pose->pelvisPitchDeg = LerpFloat(14.0f, 30.0f, fall);
        pose->pelvisYawDeg = -10.0f;
        pose->pelvisRollDeg = LerpFloat(8.0f, 22.0f, fall) + flail * 4.0f;
        pose->torsoPitchDeg = LerpFloat(38.0f, 78.0f, fall);
        pose->torsoYawDeg = 14.0f + 10.0f * fall;
        pose->headPitchDeg = LerpFloat(-16.0f, -42.0f, fall);
        pose->headYawDeg = 18.0f * fall + flail * 6.0f; // 暈眩搖頭（衰減）
        pose->shoulderLeftDeg = -55.0f - 35.0f * fall + flail * 18.0f;
        pose->shoulderRightDeg = 5.0f + 55.0f * fall - flail * 18.0f;
        pose->shoulderOutLeftDeg = 30.0f + 25.0f * fall;
        pose->shoulderOutRightDeg = 30.0f + 25.0f * fall;
        pose->elbowLeftDeg = 30.0f + 25.0f * fall + flail * 10.0f;
        pose->elbowRightDeg = 25.0f + 35.0f * fall;
        pose->hipLeftDeg = LerpFloat(-5.0f, -15.0f, fall); // 撞擊當下左腳即收回，不再往前伸入障礙盒
        pose->kneeLeftDeg = LerpFloat(-40.0f, -55.0f, fall);
        pose->ankleLeftDeg = LerpFloat(20.0f, 25.0f, fall);
        pose->hipRightDeg = LerpFloat(-28.0f, 35.0f, fall);
        pose->kneeRightDeg = LerpFloat(-42.0f, -85.0f, fall);
        pose->ankleRightDeg = LerpFloat(16.0f, -10.0f, fall);
        pose->rootBackOffset = 0.14f + 0.26f * fall; // 撞擊瞬間即後移 0.14（不等跌倒包絡），躺平時共後移 0.40
        pose->scaleY = 1.0f - 0.06f * fall;
        pose->scaleXZ = 1.0f + 0.04f * fall;
        pose->colors = flash ? FlashPalette() : NormalPalette();
        return;
    }

    // 主選單待機：自然呼吸（胸腔微起伏、骨盆微沉）與放鬆站姿，不做奔跑循環；
    // 教授開局緊追只在正式奔跑首幀才啟動（見 UpdatePlayer 內建追逐更新）。
    if (playerIdleMenu) {
        float breath = sinf(idleAnimTime * 1.7f);
        pose->pelvisHeight = 0.98f + 0.004f * breath;
        pose->pelvisPitchDeg = -1.0f;
        pose->torsoPitchDeg = -2.0f + 1.4f * breath;
        pose->headPitchDeg = 3.0f - 1.0f * breath;
        pose->headYawDeg = 4.0f * sinf(idleAnimTime * 0.5f);
        pose->hipLeftDeg = 4.0f;
        pose->hipRightDeg = -3.0f;
        pose->kneeLeftDeg = -5.0f;
        pose->kneeRightDeg = -5.0f;
        pose->shoulderLeftDeg = 0.0f;
        pose->shoulderRightDeg = 0.0f;
        pose->shoulderOutLeftDeg = 9.0f;
        pose->shoulderOutRightDeg = 9.0f;
        pose->elbowLeftDeg = 14.0f;
        pose->elbowRightDeg = 14.0f;
        pose->scaleY = 1.0f + 0.008f * breath;
        return;
    }

    // 滑行：空中急墜為前傾收腿，著地為帥氣側身滑剷（骨盆貼地、上身後仰側扭、雙臂張開平衡）。
    if (IsPlayerSliding(player)) {
        if (player->position.y > currentGroundY + 0.001f) {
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
        float animSpeed = currentRunSpeed * EnergyMultiplierInternal(); // 能量飲料連動動畫速度
        float angleFactor = ClampFloat(animSpeed / RUN_SPEED, 0.9f, 1.5f);
        // 能量飲料：跨步頻率由 runCycle 推進倍率連動，此處前傾改以遊戲速度封頂後再加 4 度，
        // 避免高速時被 24 度上限卡住而無差異；磁鐵：持續吸幣時擺幅與彈跳微幅增強（活力感）。
        bool magnetOn = magnetTimeLeft > 0.0f || GetGameplayItemStats().remaining[ITEM_CREDIT_MAGNET] > 0;
        if (magnetOn) {
            angleFactor = ClampFloat(angleFactor * 1.07f, 0.9f, 1.55f);
        }
        float leftArmSwing = -swing;
        float rightArmSwing = swing;
        float leftForward = leftArmSwing > 0.0f ? leftArmSwing : 0.0f;
        float rightForward = rightArmSwing > 0.0f ? rightArmSwing : 0.0f;
        const float halfCircle = 3.14159265f; // 對腳相位差半圈（PI 巨集已被 raylib 占用）
        pose->pelvisHeight = 0.975f + (magnetOn ? 0.042f : 0.034f) * absSwing;
        pose->pelvisPitchDeg = -3.0f;
        pose->pelvisYawDeg = -16.0f * swing * angleFactor; // 腰扭加大（與胸腔反向總扭轉約 32 度）
        pose->pelvisRollDeg = 4.5f * swing;
        pose->torsoPitchDeg = -(ClampFloat(12.0f + 0.9f * currentRunSpeed, 16.0f, 24.0f) +
                                (EnergyMultiplierInternal() > 1.0f ? 4.0f : 0.0f)); // 前傾隨速度加深，能量飲料再額外前傾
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
    currentRigPose.rootBackOffset += (target.rootBackOffset - currentRigPose.rootBackOffset) * alpha;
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
    float groundY = currentGroundY; // 已接受的合法地面（違法側牆/正面牆時不吸上台面）
    float airHeight = player->position.y - groundY;
    if (airHeight < 0.0f) {
        airHeight = 0.0f;
    }
    float heightScale = ClampFloat(1.0f - airHeight * 0.26f, 0.42f, 1.0f);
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
    rlTranslatef(centerX, groundY + 0.02f, centerZ); // 貼合斜坡地面高度 +2 公分防 Z-fighting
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

// 備援特效立即模式繪製：GP 管線內原生透明 Mesh 繪製不可靠（實測被吞），改以 rlBegin 三角網格
// 直接發射頂點（與 GP 粒子系統相同路徑），數量少（每幀數十個，不影響效能）。
static void EffTri(Vector3 a, Vector3 b, Vector3 c)
{
    rlVertex3f(a.x, a.y, a.z);
    rlVertex3f(b.x, b.y, b.z);
    rlVertex3f(c.x, c.y, c.z);
}

static void EffRevolve(Vector3 startPos, Vector3 dir, const float *axial, const float *rad, int profileCount, int sides, Color color)
{
    Vector3 bu;
    Vector3 bv;
    int i;
    int j;
    PrimBasis(dir, &bu, &bv);
    rlDisableBackfaceCulling();
    rlBegin(RL_TRIANGLES);
    rlColor4ub(color.r, color.g, color.b, color.a);
    for (i = 0; i + 1 < profileCount; i++) {
        for (j = 0; j < sides; j++) {
            float a0 = 6.2831853f * (float)j / (float)sides;
            float a1 = 6.2831853f * (float)(j + 1) / (float)sides;
            float c0 = cosf(a0);
            float s0 = sinf(a0);
            float c1 = cosf(a1);
            float s1 = sinf(a1);
            Vector3 p00 = {startPos.x + dir.x * axial[i] + (bu.x * c0 + bv.x * s0) * rad[i],
                           startPos.y + dir.y * axial[i] + (bu.y * c0 + bv.y * s0) * rad[i],
                           startPos.z + dir.z * axial[i] + (bu.z * c0 + bv.z * s0) * rad[i]};
            Vector3 p01 = {startPos.x + dir.x * axial[i] + (bu.x * c1 + bv.x * s1) * rad[i],
                           startPos.y + dir.y * axial[i] + (bu.y * c1 + bv.y * s1) * rad[i],
                           startPos.z + dir.z * axial[i] + (bu.z * c1 + bv.z * s1) * rad[i]};
            Vector3 p11 = {startPos.x + dir.x * axial[i + 1] + (bu.x * c1 + bv.x * s1) * rad[i + 1],
                           startPos.y + dir.y * axial[i + 1] + (bu.y * c1 + bv.y * s1) * rad[i + 1],
                           startPos.z + dir.z * axial[i + 1] + (bu.z * c1 + bv.z * s1) * rad[i + 1]};
            Vector3 p10 = {startPos.x + dir.x * axial[i + 1] + (bu.x * c0 + bv.x * s0) * rad[i + 1],
                           startPos.y + dir.y * axial[i + 1] + (bu.y * c0 + bv.y * s0) * rad[i + 1],
                           startPos.z + dir.z * axial[i + 1] + (bu.z * c0 + bv.z * s0) * rad[i + 1]};
            EffTri(p00, p11, p01);
            EffTri(p00, p10, p11);
            EffTri(p00, p01, p11); // 反繞序併發：GP 管線前/背面定義與直畫不同，雙繞序確保不被剔除
            EffTri(p00, p11, p10);
        }
    }
    rlEnd();
    rlEnableBackfaceCulling();
}

static void EffSphereEx(Vector3 center, float radius, int rings, int slices, Color color)
{
    float axial[17];
    float rad[17];
    Vector3 startPos;
    int i;
    if (radius <= 0.0f) return;
    if (rings < 1) rings = 1;
    if (rings > 16) rings = 16;
    if (slices < 3) slices = 3;
    if (slices > 20) slices = 20;
    startPos = (Vector3){center.x, center.y - radius, center.z};
    for (i = 0; i <= rings; i++) {
        float lat = -1.5707963f + 3.14159265f * (float)i / (float)rings;
        axial[i] = radius * (sinf(lat) + 1.0f);
        rad[i] = radius * cosf(lat);
    }
    EffRevolve(startPos, (Vector3){0.0f, 1.0f, 0.0f}, axial, rad, rings + 1, slices, color);
}

static void EffCylinder(Vector3 position, float radiusTop, float radiusBottom, float height, int sides, Color color)
{
    float axial[4] = {0.0f, 0.0f, height, height};
    float rad[4] = {0.0f, radiusBottom, radiusTop, 0.0f};
    Vector3 startPos = {position.x, position.y - height * 0.5f, position.z};
    if (sides < 3) sides = 3;
    if (sides > 20) sides = 20;
    EffRevolve(startPos, (Vector3){0.0f, 1.0f, 0.0f}, axial, rad, 4, sides, color);
}

static void EffCapsule(Vector3 startPos, Vector3 endPos, float radius, int rings, int slices, Color color)
{
    Vector3 dir = {endPos.x - startPos.x, endPos.y - startPos.y, endPos.z - startPos.z};
    float length = sqrtf(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    float axial[36];
    float rad[36];
    int pc = 0;
    int s;
    Vector3 origin;
    if (radius <= 0.0f || length < 0.000001f) return;
    if (rings < 1) rings = 1;
    if (rings > 16) rings = 16;
    if (slices < 3) slices = 3;
    if (slices > 20) slices = 20;
    dir.x /= length;
    dir.y /= length;
    dir.z /= length;
    if (radius <= 0.012f) {
        float ax2[4] = {0.0f, 0.0f, length, length};
        float rd2[4] = {0.0f, radius, radius, 0.0f};
        EffRevolve(startPos, dir, ax2, rd2, 4, 6, color);
        return;
    }
    origin = (Vector3){startPos.x - dir.x * radius, startPos.y - dir.y * radius, startPos.z - dir.z * radius};
    for (s = 0; s <= rings; s++) {
        float t = (float)s / (float)rings;
        float half = 1.5707963f * t;
        axial[pc] = radius * (1.0f - cosf(half));
        rad[pc] = radius * sinf(half);
        pc++;
    }
    axial[pc] = radius + length;
    rad[pc] = radius;
    pc++;
    for (s = 1; s <= rings; s++) {
        float t = (float)s / (float)rings;
        float half = 1.5707963f * t;
        axial[pc] = radius + length + radius * sinf(half);
        rad[pc] = radius * cosf(half);
        pc++;
    }
    EffRevolve(origin, dir, axial, rad, pc, slices, color);
}

static void EffWireSphere(Vector3 center, float radius, int rings, int slices, Color color)
{
    int i;
    int j;
    if (radius <= 0.0f) return;
    if (rings < 2) rings = 2;
    if (rings > 16) rings = 16;
    if (slices < 3) slices = 3;
    if (slices > 20) slices = 20;
    rlBegin(RL_LINES);
    rlColor4ub(color.r, color.g, color.b, color.a);
    for (i = 0; i <= rings; i++) {
        float lat = -1.5707963f + 3.14159265f * (float)i / (float)rings;
        float y = sinf(lat) * radius;
        float rr = cosf(lat) * radius;
        for (j = 0; j < slices; j++) {
            float a0 = 6.2831853f * (float)j / (float)slices;
            float a1 = 6.2831853f * (float)(j + 1) / (float)slices;
            rlVertex3f(center.x + cosf(a0) * rr, center.y + y, center.z + sinf(a0) * rr);
            rlVertex3f(center.x + cosf(a1) * rr, center.y + y, center.z + sinf(a1) * rr);
        }
    }
    for (j = 0; j < slices; j++) {
        float lon = 6.2831853f * (float)j / (float)slices;
        float cl = cosf(lon);
        float sl = sinf(lon);
        for (i = 0; i < rings; i++) {
            float la0 = -1.5707963f + 3.14159265f * (float)i / (float)rings;
            float la1 = -1.5707963f + 3.14159265f * (float)(i + 1) / (float)rings;
            rlVertex3f(center.x + cl * cosf(la0) * radius, center.y + sinf(la0) * radius, center.z + sl * cosf(la0) * radius);
            rlVertex3f(center.x + cl * cosf(la1) * radius, center.y + sinf(la1) * radius, center.z + sl * cosf(la1) * radius);
        }
    }
    rlEnd();
}

// 道具特效（全部以 powerAnimTime 為相位，僅 UpdatePlayer 推進 → 暫停自動凍結）。
// 去重原則：組員 DrawGameplay 已畫磁鐵波紋／速度線／考卷星光／通行證六角罩＋碎裂／
// 獎學金噴發，學生證藍盾由組員 DrawStudentIdShield 畫（main 於 DrawPlayer 後呼叫）；
// 本函式只在本地備援計時生效且組員統計未生效時畫同類備援特效，避免雙重疊加。
// 暈眩星圈為角色專屬反應（組員無此項），維持本模組繪製。
void PlayerDrawPowerUpEffects(const Player *player)
{
    Vector3 center = {player->position.x, player->position.y + 0.95f, player->position.z};
    int i;
    GameplayItemStats gs = GetGameplayItemStats();
    // 去重（可疊加）：同種特效只畫一次、不同種可同時疊加。組員護盾球體僅在 GP HIGH 以上或
    // Legacy 路徑（DrawStudentIdShield／DrawPassEffects）實際繪製；其餘情況（本地備援或
    // GP LOW/MEDIUM 跳過球體）由本端備援護盾補上，與組員弧線／波紋等其他效果疊加呈現。
    bool gpReady = GPSceneReady();
    bool gpShieldSpheres = gpReady && GPQuality() >= HIGH;
    bool teamIdDrawn = gs.remaining[ITEM_STUDENT_ID] > 0 && (gpShieldSpheres || !gpReady);
    bool teamPassDrawn = gs.passAvailable && (gpShieldSpheres || !gpReady);
    bool anyInv = invincibleTimeLeft > 0.0f || gs.remaining[ITEM_STUDENT_ID] > 0;
    bool anyPass = (passCharges > 0 && passTimeLeft > 0.0f) || gs.passAvailable;
    bool fxInv = anyInv && !teamIdDrawn;
    bool fxPass = anyPass && !teamPassDrawn;
    // 磁鐵/能量/考卷：組員統計生效時由組員畫（本端不重複），僅本地生效時本端備援畫（與其他種效果仍可疊加）。
    bool fxMagnet = magnetTimeLeft > 0.0f && gs.remaining[ITEM_CREDIT_MAGNET] <= 0;
    bool fxEnergy = energyDrinkTimeLeft > 0.0f && gs.remaining[ITEM_ENERGY_DRINK] <= 0;
    bool fxExam = examTimeLeft > 0.0f && gs.remaining[ITEM_PERFECT_EXAM] <= 0;
    if (fxInv) {
        float r = 1.02f + 0.04f * sinf(powerAnimTime * 6.0f);
        (DrawSphereEx)(center, r, 12, 16, Fade((Color){70, 150, 255, 255}, 0.30f));
        EffWireSphere(center, r, 8, 12, Fade((Color){120, 190, 255, 255}, 0.55f));
    }
    if (fxMagnet) {
        float groundY = currentGroundY;
        for (i = 0; i < 3; i++) {
            float phase = FractFloat(powerAnimTime * 0.6f + (float)i / 3.0f);
            float rr = 0.4f + phase * 2.2f;
            (DrawCylinder)((Vector3){player->position.x, groundY + 0.03f + (float)i * 0.012f, player->position.z},
                         rr, rr, 0.012f, 28, Fade((Color){170, 90, 255, 255}, (1.0f - phase) * 0.50f));
        }
    }
    if (fxEnergy) {
        for (i = 0; i < 20; i++) {
            float phase = FractFloat(powerAnimTime * 1.5f + (float)i * 0.37f);
            float zz = player->position.z + 0.3f + phase * 3.5f;
            float xx = player->position.x + sinf((float)i * 7.3f) * 0.7f;
            float yy = player->position.y + 0.3f + FractFloat((float)i * 0.61f) * 1.3f;
            EffCapsule((Vector3){xx, yy, zz}, (Vector3){xx, yy, zz + 0.5f},
                        0.012f, 3, 6, Fade((Color){255, 170, 60, 255}, (1.0f - phase) * 0.7f));
        }
        // 能量拖尾粒子：身後低處橘金拖尾（向後下方消散）。
        for (i = 0; i < 10; i++) {
            float phase = FractFloat(powerAnimTime * 0.9f + (float)i * 0.1f);
            float zz = player->position.z + 0.2f + phase * 1.8f;
            Vector3 p1 = {player->position.x + sinf((float)i * 5.1f) * 0.25f,
                          player->position.y + 0.15f + FractFloat((float)i * 0.37f) * 0.5f, zz};
            Vector3 p2 = {p1.x, p1.y - 0.08f, p1.z + 0.3f};
            EffCapsule(p1, p2, 0.016f, 3, 6, Fade((Color){255, 170, 60, 255}, (1.0f - phase) * 0.5f));
        }
    }
    if (fxExam) {
        for (i = 0; i < 10; i++) {
            float a = powerAnimTime * 2.2f + (float)i * 0.6283185f;
            Vector3 pos = {player->position.x + cosf(a) * 0.85f,
                           player->position.y + 1.1f + sinf(powerAnimTime * 3.0f + (float)i) * 0.15f,
                           player->position.z + sinf(a) * 0.85f};
            EffSphereEx(pos, 0.045f, 6, 8, Fade((Color){255, 205, 60, 255}, 0.9f));
        }
    }
    if (fxPass) {
        EffWireSphere(center, 1.12f, 6, 8, Fade((Color){40, 220, 160, 255}, 0.55f));
    }
    if (shatterTimeLeft > 0.0f) {
        float prog = 1.0f - shatterTimeLeft / PLAYER_SHATTER_DURATION;
        for (i = 0; i < 14; i++) {
            float a = (float)i * 2.449f;
            float rr = 0.9f + prog * 0.8f;
            Vector3 p1 = {center.x + cosf(a) * rr, center.y + sinf(a * 1.7f) * 0.7f * (0.4f + prog),
                          center.z + sinf(a) * rr};
            Vector3 p2 = {p1.x + cosf(a) * 0.12f, p1.y + 0.03f, p1.z + sinf(a) * 0.12f};
            EffCapsule(p1, p2, 0.014f, 3, 6, Fade((Color){40, 220, 160, 255}, (1.0f - prog) * 0.9f));
        }
    }
    // 暈眩星圈：撞擊跌倒期間金色星環繞頭頂旋轉（隨跌倒包絡下降並後移）。
    if (IsPlayerHit(player)) {
        float hitT = ClampFloat((PLAYER_HIT_DURATION - hitTimeLeft) / PLAYER_HIT_DURATION, 0.0f, 1.0f);
        float fx = ClampFloat((hitT - 0.10f) / 0.45f, 0.0f, 1.0f);
        float fall = fx * fx * (3.0f - 2.0f * fx);
        Vector3 headC = {player->position.x,
                         player->position.y + LerpFloat(1.55f, 0.85f, fall),
                         player->position.z + LerpFloat(0.1f, 0.55f, fall) + currentRigPose.rootBackOffset};
        int di;
        for (di = 0; di < 5; di++) {
            float a = powerAnimTime * 7.0f + (float)di * 1.2566371f;
            Vector3 pos = {headC.x + cosf(a) * 0.32f, headC.y + sinf(a * 1.3f) * 0.06f, headC.z + sinf(a) * 0.18f};
            EffSphereEx(pos, 0.035f, 5, 7, Fade((Color){255, 215, 80, 255}, 0.9f));
            EffCapsule((Vector3){pos.x - 0.05f, pos.y, pos.z}, (Vector3){pos.x + 0.05f, pos.y, pos.z},
                        0.01f, 2, 5, Fade((Color){255, 215, 80, 255}, 0.7f));
        }
    }
    if (scholarshipBurstTimeLeft > 0.0f) {
        float prog = 1.0f - scholarshipBurstTimeLeft / PLAYER_BURST_DURATION;
        EffWireSphere(center, 0.3f + prog * 1.6f, 8, 12, Fade((Color){255, 215, 80, 255}, (1.0f - prog) * 0.6f));
        for (i = 0; i < 12; i++) {
            float a = (float)i * 2.61799f;
            float rr = 0.3f + prog * 1.4f;
            Vector3 pos = {center.x + cosf(a) * rr, center.y + sinf(a * 2.3f) * 0.6f * prog,
                           center.z + sinf(a) * rr};
            EffSphereEx(pos, 0.04f, 6, 8, Fade((Color){255, 215, 80, 255}, (1.0f - prog) * 0.95f));
        }
    }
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
    primStream = 0;
    primIndex[0] = 0; // 學生烘焙快取依呼叫序索引（每幀重置，先前幀已生成的槽位直接重用）
    DrawGroundShadow(player);
    DrawRigPlayer(player, &currentRigPose);
    // 道具備援特效不在此畫：改由 PlayerDrawPowerUpEffects 於 GPScene 外另開 3D 段呼叫（見 player.h）。
    if (autoChaseEnabled) {
        DrawProfessorChaser(&autoChaser); // 內建追逐教授（緊追時出現在畫面下方右偏位置）
    }
}
// ---- 追逐教授（ProfessorChaser）：開局緊追／絆倒重追／撲抓／同步閃避 ----
// 三角面預算（依各圖元細分參數估算：球體 2*slices*(rings-1)、圓柱 4*sides、膠囊 slices*(2*rings+6)）：
// 頭部約 1094＋軀幹約 560＋雙臂約 496＋講義約 176＋雙腿約 584＋骨盆 90＋頸 32 ≈ 3032，落在 2800~3200 目標區間。

void InitProfessorChaser(ProfessorChaser *chaser)
{
    if (chaser == NULL) {
        return;
    }
    *chaser = (ProfessorChaser){0};
    chaser->position = (Vector3){0.0f, 0.0f, 12.0f}; // 未生成前置於鏡頭後方
    chaser->chaseDistance = 0.82f;
}

void ResetProfessorChaser(ProfessorChaser *chaser)
{
    InitProfessorChaser(chaser);
    stumbleChasePending = false;
    caughtPending = false;
    playerCaught = false;
    lastChaserNear = false;
    lastChaserOnScreen = false;
}

void TriggerProfessorChase(ProfessorChaser *chaser, const Player *player)
{
    if (chaser == NULL || player == NULL) {
        return;
    }
    chaser->started = true;
    chaser->active = true;
    chaser->visible = true;
    chaser->chaseTimeLeft = 5.5f;
    chaser->chaseDistance = 0.80f;
    chaser->grabTimeLeft = 0.0f;
    chaser->runInTimeLeft = 0.0f;
    chaser->runInCatch = false;
    chaser->retreatSpeed = 0.0f;
    chaser->position.z = player->position.z + 0.80f;
}

bool IsProfessorChasing(const ProfessorChaser *chaser)
{
    return chaser != NULL && chaser->started && chaser->visible && chaser->chaseTimeLeft > 0.0f;
}

void UpdateProfessorChaser(ProfessorChaser *chaser, const Player *player, float dt)
{
    bool hitEdge;
    bool stumbleEvent;
    float followAlpha;
    float chaserGroundY = 0.0f; // 本幀追逐者腳下地面高度（下方依自身位置查詢）
    if (chaser == NULL || player == NULL) {
        return;
    }
    if (dt < 0.0f) {
        dt = 0.0f;
    }
    // 首次更新：開局生成於玩家後方 Z = +0.82、X 右偏 +0.35 緊追 4.5 秒。
    if (!chaser->started) {
        chaser->started = true;
        chaser->active = true;
        chaser->visible = true;
        chaser->chaseTimeLeft = 4.5f;
        chaser->chaseDistance = 0.82f;
        chaser->retreatSpeed = 0.0f;
        chaser->position = (Vector3){player->position.x + 0.35f, 0.0f, player->position.z + 0.82f};
        chaser->laneX = player->position.x + 0.35f;
    }
    // 絆倒偵測：玩家碰撞狀態上升沿（擦撞／絆倒）或 PlayerTriggerStumble 請求。
    hitEdge = IsPlayerHit(player) && !chaser->prevPlayerHit;
    chaser->prevPlayerHit = IsPlayerHit(player);
    stumbleEvent = hitEdge || stumbleChasePending || caughtPending;
    if (stumbleEvent) {
        float dz = chaser->position.z - player->position.z;
        bool prot = IsPlayerInvincible(player) || GetPlayerPassCharges(player) > 0;
        stumbleChasePending = false;
        caughtPending = false;
        if (!prot && hitEdge) {
            // 致命撞擊：追逐者衝向玩家撲抓。已在畫面內近身旁（dz<=1.6）才直接撲抓；
            // 在畫面外或退後隱藏時不瞬移：放到畫面外 +6.0 公尺，以 runIn 高速衝刺跑入（約 0.5 秒），到達才撲抓。
            float dzNow = chaser->position.z - player->position.z;
            chaser->visible = true;
            chaser->active = true;
            chaser->chaseDistance = 0.80f;
            chaser->grabTimeLeft = 0.0f;
            if (dzNow <= 1.6f) {
                playerCaught = true;
                chaser->runInTimeLeft = 0.0f;
                chaser->runInCatch = true;
                chaser->grabTimeLeft = 0.9f;
            } else {
                chaser->runInCatch = true; // 跑入到達才撲抓（危機召回的 runInCatch=false 只緊追不抓）
                if (dzNow > 6.0f) { // 已退後隱藏（鏡頭外）：放到鏡頭下方畫面外 +6.0，隨即衝刺跑入
                    chaser->position.z = player->position.z + 6.0f;
                    chaser->laneX = player->position.x + 0.35f;
                    chaser->position.x = chaser->laneX;
                    dzNow = 6.0f;
                }
                // 跑入時間控在約 0.5 秒內（學生暈眩期 0.6 秒內到達被抓，避免遊戲先結算看不到撲抓）。
                chaser->runInTimeLeft = ClampFloat((dzNow - 0.85f) / 11.0f, 0.25f, 0.6f);
                chaser->chaseTimeLeft = chaser->runInTimeLeft;
            }
        } else if (chaser->visible && dz < 2.5f && chaser->chaseTimeLeft > 0.0f && !prot) {
            // 緊追期間二次失誤且無保護：立刻撲抓（主程式見 IsPlayerCaught 切 GAME_OVER）。
            playerCaught = true;
            chaser->grabTimeLeft = 0.7f;
        } else {
            // 危機召回/重新緊追：不瞬移。近處直接緊追；遠處/隱藏時放到畫面外 +6.0 以 runIn 跑入（不撲抓）。
            float dzNow = chaser->position.z - player->position.z;
            chaser->visible = true;
            chaser->active = true;
            chaser->chaseDistance = 0.80f;
            chaser->grabTimeLeft = 0.0f;
            chaser->runInCatch = false;
            chaser->retreatSpeed = 0.0f;
            if (dzNow <= 1.6f) {
                chaser->runInTimeLeft = 0.0f;
                chaser->chaseTimeLeft = 5.5f;
            } else {
                if (dzNow > 6.0f) {
                    chaser->position.z = player->position.z + 6.0f;
                    chaser->laneX = player->position.x + 0.35f;
                    chaser->position.x = chaser->laneX;
                    dzNow = 6.0f;
                }
                chaser->runInTimeLeft = ClampFloat((dzNow - 0.85f) / 11.0f, 0.25f, 0.6f);
                chaser->chaseTimeLeft = 5.5f + chaser->runInTimeLeft;
            }
        }
    }
    if (chaser->chaseTimeLeft > 0.0f) {
        chaser->chaseTimeLeft -= dt;
        if (chaser->chaseTimeLeft < 0.0f) {
            chaser->chaseTimeLeft = 0.0f;
        }
    }
    if (chaser->grabTimeLeft > 0.0f) {
        chaser->grabTimeLeft -= dt;
        if (chaser->grabTimeLeft < 0.0f) {
            chaser->grabTimeLeft = 0.0f;
        }
    }
    // 智慧跟隨：跑道 X 以 0.15 秒時間常數平滑延遲跟隨玩家並右偏 +0.35（避開學生背影、確保鏡頭可見）。
    followAlpha = 1.0f - expf(-dt / 0.15f);
    chaser->laneX += ((player->position.x + 0.35f) - chaser->laneX) * followAlpha;
    chaser->position.x = chaser->laneX;
    // 斜坡同步：依追逐者自身 (x, z) 查詢地面與坡度（換道延遲後位置），坡度傾斜平滑趨近。
    // 抬升門檻與玩家相同（MAX_STEP_UP 三條件）：違法吸台時不更新接受高度（不彈回，僅維持原高度跟隨）。
    {
        float targetGroundY = QueryGroundYAt(chaser->position.x, chaser->position.z);
        bool wasGroundedPrevC = chaser->position.y <= chaser->groundY + 0.001f && chaser->verticalVelocity == 0.0f;
        bool legalC = (wasGroundedPrevC && targetGroundY - chaser->groundY <= PLAYER_MAX_STEP_UP) ||
                      (targetGroundY - chaser->position.y <= PLAYER_MAX_STEP_UP) ||
                      (chaser->position.y >= targetGroundY - 0.15f);
        if (legalC) {
            float prevChaserY = chaser->position.y;
            chaser->groundY = targetGroundY;
            // 下坡貼地小跑（與玩家相同跟隨規則，避免下坡離地切換下落姿勢）。
            if (wasGroundedPrevC && chaser->verticalVelocity == 0.0f && prevChaserY > targetGroundY &&
                prevChaserY - targetGroundY <= GetPlayerRunSpeed() * dt * 0.45f + 0.03f) {
                chaser->position.y = targetGroundY;
            }
        }
        chaserGroundY = chaser->groundY;
    }
    {
        float slopeTarget = SlopePitchFor(chaser->position.x, chaser->position.z);
        chaser->slopePitchDeg += (slopeTarget - chaser->slopePitchDeg) * followAlpha;
    }
    // 前後距離：畫面外跑入（固定相對速度 11.0 公尺／秒衝刺，約 0.5 秒到達才撲抓）／緊追貼近 chaseDistance
    // （開局 +0.82／重追 +0.80）／撲抓貼近 +0.85／無緊追時加速退後至 >+6.0 隱藏。
    if (chaser->runInTimeLeft > 0.0f) {
        float tz = player->position.z + 0.85f;
        float step = 11.0f * dt;
        if (chaser->position.z - tz <= step || chaser->runInTimeLeft <= dt) {
            chaser->position.z = tz;
            chaser->runInTimeLeft = 0.0f;
            if (chaser->runInCatch) {
                chaser->chaseTimeLeft = 0.0f;
                chaser->grabTimeLeft = 0.9f;
                playerCaught = true; // 跑入到達身後才正式被抓到
            }
            // 非撲抓跑入（危機召回）：到達後維持 chaseTimeLeft（已預先設定約 5.5 秒）繼續緊追。
        } else {
            chaser->position.z -= step;
            chaser->runInTimeLeft -= dt;
        }
    } else if (chaser->grabTimeLeft > 0.0f) {
        float tz = player->position.z + 0.85f;
        chaser->position.z += (tz - chaser->position.z) * ClampFloat(dt * 10.0f, 0.0f, 1.0f);
    } else if (chaser->chaseTimeLeft > 0.0f) {
        float tz = player->position.z + chaser->chaseDistance;
        chaser->position.z += (tz - chaser->position.z) * ClampFloat(dt * 6.0f, 0.0f, 1.0f);
    } else if (chaser->visible) {
        chaser->retreatSpeed += dt * 4.0f;
        chaser->position.z += chaser->retreatSpeed * dt;
        if (chaser->position.z > player->position.z + 6.0f) {
            chaser->visible = false; // 退到鏡頭後方隱藏，等待下次絆倒重新衝出
        }
    }
    lastChaserNear = chaser->visible && chaser->chaseTimeLeft > 0.0f &&
                     (chaser->position.z - player->position.z) < 2.5f;
    lastChaserOnScreen = chaser->started && chaser->visible &&
                         (chaser->position.z - player->position.z) < 6.0f;
    // 同步閃避：玩家起跳沿 → 教授起跳；玩家滑行中 → 教授低頭（鏡像同一批障礙物）。
    {
        bool pJump = IsPlayerJumping(player);
        if (pJump && !chaser->prevPlayerJumping && chaser->position.y <= chaserGroundY + 0.001f && chaser->verticalVelocity == 0.0f) {
            chaser->verticalVelocity = 11.0f;
        }
        chaser->prevPlayerJumping = pJump;
    }
    if (IsPlayerSliding(player) && chaser->slideTimeLeft <= 0.0f && chaser->position.y <= chaserGroundY + 0.001f) {
        chaser->slideTimeLeft = 0.6f;
    }
    if (chaser->slideTimeLeft > 0.0f) {
        chaser->slideTimeLeft -= dt;
        if (chaser->slideTimeLeft < 0.0f) {
            chaser->slideTimeLeft = 0.0f;
        }
    }
    // 跳躍物理（與玩家相同重力與梯形積分，著地基準為追逐者腳下 groundY，斜坡上不埋地不懸空）。
    if (chaser->position.y > chaserGroundY + 0.001f || chaser->verticalVelocity != 0.0f) {
        float vyBefore = chaser->verticalVelocity;
        chaser->verticalVelocity -= 30.0f * dt;
        chaser->position.y += vyBefore * dt - 15.0f * dt * dt;
        if (chaser->position.y <= chaserGroundY + 0.001f) {
            chaser->position.y = chaserGroundY;
            chaser->verticalVelocity = 0.0f;
        }
    }
    // 貼坡：著地時跟隨上坡，下坡由重力平滑落下（與玩家相同規則）。
    if (chaser->verticalVelocity == 0.0f && chaser->position.y < chaserGroundY) {
        chaser->position.y = chaserGroundY;
    }
    // 奔跑相位（衝刺節奏快於玩家；滑行／撲抓／滯空時暫停推進）。
    if (chaser->grabTimeLeft <= 0.0f && chaser->slideTimeLeft <= 0.0f &&
        chaser->position.y <= chaserGroundY + 0.001f && chaser->verticalVelocity == 0.0f) {
        chaser->runCycle += GetPlayerRunSpeed() * (chaser->runInTimeLeft > 0.0f ? 2.6f : 1.75f) * dt; // 跑入衝刺時步頻同步加速
        while (chaser->runCycle > 6.2831855f) {
            chaser->runCycle -= 6.2831855f;
        }
    }
}

// 以細分球體＋矩陣縮放畫橢圓球（教授模型專用，細分刻意壓低以控制總面數）。
static void DrawScaledSphereEx(Vector3 center, float radius, int rings, int slices,
                               float sx, float sy, float sz, Color color)
{
    rlPushMatrix();
    rlTranslatef(center.x, center.y, center.z);
    rlScalef(sx, sy, sz);
    rlTranslatef(-center.x, -center.y, -center.z);
    DrawSphereEx(center, radius, rings, slices, color);
    rlPopMatrix();
}

// 教授四層柔邊漸層陰影（與玩家同款，隨高度縮小淡化、閃避時拉長）。
static void DrawChaserShadow(const ProfessorChaser *chaser)
{
    static const float layerRadii[4] = {0.56f, 0.47f, 0.39f, 0.32f};
    static const float layerAlphas[4] = {0.03f, 0.08f, 0.16f, 0.26f};
    float groundY = chaser->groundY; // 已接受的合法地面（與玩家相同門檻）
    float airHeight = chaser->position.y - groundY;
    if (airHeight < 0.0f) {
        airHeight = 0.0f;
    }
    float heightScale = ClampFloat(1.0f - airHeight * 0.26f, 0.42f, 1.0f);
    float slideK = chaser->slideTimeLeft > 0.0f ? 1.0f : 0.0f;
    int layer;
    rlPushMatrix();
    rlTranslatef(chaser->position.x - 0.07f, groundY + 0.02f, chaser->position.z + 0.09f);
    rlScalef(LerpFloat(1.0f, 0.8f, slideK), 1.0f, LerpFloat(1.0f, 1.6f, slideK));
    for (layer = 0; layer < 4; layer++) {
        DrawCylinder((Vector3){0.0f, (float)layer * 0.0015f, 0.0f},
                     layerRadii[layer] * heightScale, layerRadii[layer] * heightScale,
                     0.02f, 20, Fade(BLACK, layerAlphas[layer] * heightScale));
    }
    rlPopMatrix();
}

#undef DrawCapsule // 學生快速膠囊巨集到此為止，教授段落使用下方專用定義

// 教授專用快速膠囊：半徑 <=0.012 的微型膠囊（車縫／髮束／摺痕）改以即時模式圓柱繪製，
// 避免每幀數千次 DrawCapsule 的網格產製開銷（與教授同跑時流暢度）；
// 其餘膠囊維持原生 DrawCapsule 平滑外觀。此輔助僅供教授模型段落使用，不影響學生。
static void DrawProfCapsuleCheap(Vector3 startPos, Vector3 endPos, float radius, int rings, int slices, Color color)
{
    (void)rings;
    (void)slices;
    if (radius <= 0.012f) {
        DrawCylinderEx(startPos, endPos, radius, radius, 6, color); // 經上方巨集走快取圓柱
    } else {
        DrawCachedCapsule(startPos, endPos, radius, rings, slices, color);
    }
}
#define DrawCapsule DrawProfCapsuleCheap

// 追逐女生程序化模型（階層骨架：骨盆 -> 胸腔 -> 頸／頭、肩 -> 肘 -> 手；骨盆 -> 髖 -> 膝 -> 踝）。
// 配色：深棕黑髮包子頭＋金髮簪、暖膚、白色短袖上衣＋酒紅領結、黑色長裙（裙襬跟腳）、黑色平底鞋；
// 左手提三袋白色塑膠袋、右手提空貓籠。追逐邏輯不變，僅外型換裝（型別名維持相容）。
static void DrawProfessorChaserModel(const ProfessorChaser *chaser)
{
    const Color skin = {242, 205, 170, 255};
    const Color hairC = {45, 32, 24, 255};            // 深棕黑髮（包子頭＋髮簪）
    const Color topWhite = {243, 243, 245, 255};          // 白色短袖上衣
    const Color topTrim = {150, 158, 172, 255};      // 上衣領口／袖口藍灰飾邊
    const Color shirtW = {250, 250, 248, 255};
    const Color skirtC = {30, 30, 38, 255};           // 黑色長裙
    const Color skirtDark = {18, 18, 24, 255};
    const Color bagWhite = {238, 240, 242, 255};      // 白色塑膠袋
    const Color cageC = {110, 140, 165, 255};         // 貓籠淺藍灰塑膠框
    const Color shoeBlack = {35, 30, 28, 255};        // 黑色平底鞋
    const Color eyeBlack = {18, 18, 20, 255};
    float run = chaser->runCycle;
    float swing = sinf(run);
    bool airborne = chaser->position.y > chaser->groundY + 0.001f ||
                    chaser->verticalVelocity > 0.0f;
    bool duck = chaser->slideTimeLeft > 0.0f;
    bool grab = chaser->grabTimeLeft > 0.0f;
    float pelvisH = 0.96f;
    float torsoPitch = -14.0f;
    float torsoYaw = 6.0f * swing;
    float pelvisYaw = -6.0f * swing;
    float headPitch = 8.0f;
    float hipL, kneeL, ankL, hipR, kneeR, ankR, shL, shR, elL, elR, outL = 14.0f, outR = 14.0f;
    int si;
    if (grab) {
        pelvisH = 0.92f; torsoPitch = -30.0f; headPitch = 18.0f;
        hipL = 45.0f; kneeL = -70.0f; ankL = -10.0f;
        hipR = -15.0f; kneeR = -25.0f; ankR = 18.0f;
        shL = 72.0f; shR = 72.0f; elL = 18.0f; elR = 18.0f; outL = 20.0f; outR = 20.0f;
    } else if (duck) {
        pelvisH = 0.62f; torsoPitch = -48.0f; headPitch = 26.0f;
        hipL = 70.0f; kneeL = -25.0f; ankL = -10.0f;
        hipR = 30.0f; kneeR = -95.0f; ankR = 20.0f;
        shL = -40.0f; shR = -35.0f; elL = 25.0f; elR = 30.0f; outL = 30.0f; outR = 30.0f;
    } else if (airborne) {
        pelvisH = 0.98f; torsoPitch = -10.0f;
        hipL = 58.0f; kneeL = -80.0f; ankL = -12.0f;
        hipR = -22.0f; kneeR = -28.0f; ankR = 22.0f;
        shL = 30.0f; shR = 55.0f; elL = 40.0f; elR = 45.0f; outL = 45.0f; outR = 45.0f;
    } else {
        float af = ClampFloat(GetPlayerRunSpeed() / RUN_SPEED, 0.9f, 1.3f);
        pelvisH = 0.955f + 0.02f * (swing >= 0.0f ? swing : -swing);
        // 提著塑膠袋與貓籠小步跑：步幅再收小、膝彎減量，配合跟腿裙襬避免腳穿出裙面。
        hipL = ClampFloat((swing >= 0.0f ? 38.0f : 27.0f) * swing * af, -34.0f, 42.0f);
        hipR = ClampFloat((-swing >= 0.0f ? 38.0f : 27.0f) * -swing * af, -34.0f, 42.0f);
        kneeL = -ClampFloat(38.0f - 26.0f * sinf(run - 0.85f), 8.0f, 68.0f);
        kneeR = -ClampFloat(38.0f - 26.0f * sinf(run + 3.14159265f - 0.85f), 8.0f, 68.0f);
        ankL = ClampFloat(-14.0f * swing + 6.0f, -16.0f, 24.0f);
        ankR = ClampFloat(14.0f * swing + 6.0f, -16.0f, 24.0f);
        // 雙手提物：肩擺減半、肘固定微彎托住袋與籠，外展讓物品避開裙襬與雙腿。
        shL = (swing <= 0.0f ? 38.0f : 32.0f) * -swing * af * 0.45f;
        shR = (swing >= 0.0f ? 38.0f : 32.0f) * swing * af * 0.5f;
        elL = ClampFloat(52.0f + 8.0f * (swing < 0.0f ? -swing : 0.0f), 46.0f, 64.0f);
        elR = ClampFloat(55.0f + 8.0f * (swing > 0.0f ? swing : 0.0f), 48.0f, 68.0f);
        outL = 24.0f; outR = 26.0f;
    }
    rlPushMatrix();
    rlTranslatef(chaser->position.x, chaser->position.y, chaser->position.z);
    rlRotatef(-chaser->slopePitchDeg, 1.0f, 0.0f, 0.0f); // 斜坡傾斜（上坡前傾、下坡後收）
    // 骨盆 Root。
    rlPushMatrix();
    rlTranslatef(0.0f, pelvisH, 0.0f);
    rlRotatef(-3.0f, 1.0f, 0.0f, 0.0f);
    rlRotatef(pelvisYaw, 0.0f, 1.0f, 0.0f);
    DrawScaledSphereEx((Vector3){0.0f, 0.0f, 0.0f}, 0.165f, 6, 9, 1.08f, 0.72f, 0.88f, skirtC); // 裙子腰頭（黑色長裙）
    // 骨盆細節（與學生同級密度）：腰帶環帶、腰襻、腰圍車縫、前袋車縫、門襟、臀下摺痕、表面皺褶網格、髖窩過渡球。
    {
        int k;
        int s;
        for (k = 0; k < 20; k++) {
            float a = (float)k * 0.3141593f;
            float a2 = a + 0.22f;
            DrawCapsule((Vector3){cosf(a) * 0.175f, 0.06f, sinf(a) * 0.135f},
                        (Vector3){cosf(a2) * 0.175f, 0.06f, sinf(a2) * 0.135f},
                        0.014f, 3, 8, skirtDark);                            // 裙頭環帶
        }
        for (k = 0; k < 8; k++) {
            float a = (float)k * 0.7853982f + 0.4f;
            DrawCapsule((Vector3){cosf(a) * 0.172f, 0.02f, sinf(a) * 0.132f},
                        (Vector3){cosf(a) * 0.172f, 0.10f, sinf(a) * 0.132f},
                        0.012f, 3, 8, ShadeColor(skirtC, 0.85f));          // 裙襻
        }
        for (s = -1; s <= 1; s += 2) {
            int j;
            for (j = 0; j < 8; j++) {
                float a = (float)j * 0.7853982f;
                float a2 = a + 0.45f;
                DrawCapsule((Vector3){(float)s * 0.09f + cosf(a) * 0.045f, 0.02f + sinf(a) * 0.05f, -0.125f},
                            (Vector3){(float)s * 0.09f + cosf(a2) * 0.045f, 0.02f + sinf(a2) * 0.05f, -0.125f},
                            0.006f, 3, 8, ShadeColor(skirtC, 1.35f));       // 裙側車縫
            }
            DrawCapsule((Vector3){(float)s * 0.04f, -0.075f, 0.115f}, (Vector3){(float)s * 0.13f, -0.075f, 0.115f},
                        0.008f, 3, 8, ShadeColor(skirtC, 0.85f));          // 裙下摺痕
            DrawCapsule((Vector3){(float)s * 0.04f, -0.09f, 0.11f}, (Vector3){(float)s * 0.13f, -0.09f, 0.11f},
                        0.008f, 3, 8, ShadeColor(skirtC, 0.85f));
        }
        for (k = 0; k < 16; k++) {
            float a = (float)k * 0.3926991f;
            float a2 = a + 0.28f;
            DrawCapsule((Vector3){cosf(a) * 0.17f, 0.10f, sinf(a) * 0.13f},
                        (Vector3){cosf(a2) * 0.17f, 0.10f, sinf(a2) * 0.13f},
                        0.007f, 3, 8, ShadeColor(skirtC, 1.3f));          // 裙腰車縫
        }
        for (k = 0; k < 6; k++) {
            float yy = 0.07f - (float)k * 0.018f;
            DrawCapsule((Vector3){0.0f, yy, -0.135f}, (Vector3){0.0f, yy - 0.015f, -0.135f},
                        0.006f, 3, 8, ShadeColor(skirtC, 0.85f));          // 裙前車縫
        }
        for (k = 0; k < 2; k++) {
            float yy = -0.02f + (float)k * 0.06f;
            int j;
            for (j = 0; j < 13; j++) {
                float a = (float)j * 0.4833219f;
                DrawCapsule((Vector3){cosf(a) * 0.17f, yy, sinf(a) * 0.13f},
                            (Vector3){cosf(a) * 0.172f, yy + 0.03f, sinf(a) * 0.132f},
                            0.008f, 3, 8, ShadeColor(skirtC, 0.92f));      // 裙腰表面皺褶
            }
        }
        DrawScaledSphereEx((Vector3){-0.105f, -0.01f, 0.02f}, 0.085f, 5, 8, 0.92f, 0.95f, 0.95f, skirtC);
        DrawScaledSphereEx((Vector3){0.105f, -0.01f, 0.02f}, 0.085f, 5, 8, 0.92f, 0.95f, 0.95f, skirtC);
    }
    // 黑色長裙上段（骨盆百褶垂至大腿中段，前襬依同側大腿前頂讓位後抬高、後襬依小腿後彎讓位）；
    // 膝下段由大腿節點上的腿襬圓筒負責（見雙腿段），兩段銜接成完整長裙，雙腳不穿出裙面。
    {
        float hemX[36];
        float hemY[36];
        float hemZ[36];
        float fwdL = ClampFloat(sinf(hipL * 0.0174533f), 0.0f, 1.0f);
        float fwdR = ClampFloat(sinf(hipR * 0.0174533f), 0.0f, 1.0f);
        float backL = ClampFloat(ClampFloat(-sinf(hipL * 0.0174533f), 0.0f, 1.0f) * 0.7f +
                                 ClampFloat(-kneeL / 90.0f, 0.0f, 1.0f) * 0.5f, 0.0f, 1.0f);
        float backR = ClampFloat(ClampFloat(-sinf(hipR * 0.0174533f), 0.0f, 1.0f) * 0.7f +
                                 ClampFloat(-kneeR / 90.0f, 0.0f, 1.0f) * 0.5f, 0.0f, 1.0f);
        float swingLag = sinf(run - 0.6f);
        int k;
        for (k = 0; k < 36; k++) {
            float a = (float)k * 0.1745329f;
            float cx = cosf(a);
            float sz = sinf(a);
            float fwd = cx < 0.0f ? fwdL : fwdR;
            float back = cx < 0.0f ? backL : backR;
            float frontW = sz < 0.0f ? -sz : 0.0f;
            float backW = sz > 0.0f ? sz : 0.0f;
            Vector3 waist;
            Vector3 hem;
            if (frontW > 0.25f && cx > -0.45f && cx < 0.45f) fwd = fwdL > fwdR ? fwdL : fwdR;
            if (backW > 0.25f && cx > -0.45f && cx < 0.45f) back = backL > backR ? backL : backR;
            waist = (Vector3){cx * 0.172f, 0.09f, sz * 0.132f};
            hemX[k] = cx * (0.265f + 0.02f * fwd * frontW);
            hemY[k] = -0.34f + fwd * frontW * 0.26f + back * backW * 0.16f +
                      -cx * swingLag * 0.04f + sinf(run * 2.0f - 0.6f + a * 3.0f) * 0.016f;
            hemZ[k] = sz * (0.235f + 0.015f * back * backW) - fwd * frontW * 0.24f + back * backW * 0.18f +
                      sinf(run * 2.0f - 0.9f + a * 2.0f) * 0.012f;
            hem = (Vector3){hemX[k], hemY[k], hemZ[k]};
            DrawCapsule(waist, hem, 0.024f, 3, 8, ShadeColor(skirtC, (k % 2) ? 0.95f : 1.08f));
        }
        for (k = 0; k < 36; k++) {
            float a = (float)k * 0.1745329f + 0.0872665f;
            float cx = cosf(a);
            float sz = sinf(a);
            float fwd = cx < 0.0f ? fwdL : fwdR;
            float back = cx < 0.0f ? backL : backR;
            float frontW = sz < 0.0f ? -sz : 0.0f;
            float backW = sz > 0.0f ? sz : 0.0f;
            Vector3 waist = {cx * 0.168f, 0.085f, sz * 0.128f};
            Vector3 hem;
            if (frontW > 0.25f && cx > -0.45f && cx < 0.45f) fwd = fwdL > fwdR ? fwdL : fwdR;
            if (backW > 0.25f && cx > -0.45f && cx < 0.45f) back = backL > backR ? backL : backR;
            hem = (Vector3){cx * 0.245f, -0.31f + fwd * frontW * 0.25f + back * backW * 0.15f - cx * swingLag * 0.038f +
                            sinf(run * 2.0f - 0.9f + a * 3.0f) * 0.013f,
                            sz * 0.219f - fwd * frontW * 0.23f + back * backW * 0.17f};
            DrawCapsule(waist, hem, 0.022f, 3, 8, ShadeColor(skirtC, 0.82f));
        }
        for (k = 0; k < 36; k++) {
            int n = (k + 1) % 36;
            DrawCapsule((Vector3){hemX[k], hemY[k], hemZ[k]}, (Vector3){hemX[n], hemY[n], hemZ[n]},
                        0.012f, 3, 8, ShadeColor(skirtC, 1.25f));          // 裙襬封邊環
        }
        for (k = 0; k < 16; k++) {
            float a = (float)k * 0.3926991f;
            float a2 = a + 0.30f;
            DrawCapsule((Vector3){cosf(a) * 0.176f, 0.095f, sinf(a) * 0.134f},
                        (Vector3){cosf(a2) * 0.176f, 0.095f, sinf(a2) * 0.134f},
                        0.016f, 3, 8, skirtDark);                            // 裙腰頭
        }
    }
    // 雙腿（髖 -> 膝 -> 踝 -> 裙下小腿與黑鞋）。
    for (si = 0; si < 2; si++) {
        float sideX = si == 0 ? -0.105f : 0.105f;
        float hip = si == 0 ? hipL : hipR;
        float knee = si == 0 ? kneeL : kneeR;
        float ank = si == 0 ? ankL : ankR;
        rlPushMatrix();
        rlTranslatef(sideX, -0.02f, 0.0f);
        rlRotatef(hip, 1.0f, 0.0f, 0.0f);
        DrawSphereEx((Vector3){0.0f, 0.0f, 0.0f}, 0.07f, 6, 9, skin);
        DrawCapsule((Vector3){0.0f, 0.02f, 0.0f}, (Vector3){0.0f, -0.44f, 0.0f}, 0.062f, 2, 6, skin);
        DrawCapsule((Vector3){0.0f, 0.05f, 0.0f}, (Vector3){0.0f, -0.08f, 0.0f}, 0.06f, 3, 8, skin); // 髖關節跨越膠囊
        // 長裙腿襬（綁在大腿節點、隨髖擺動）：裙身沿大腿軸向覆至膝下再略伸，膝蓋永遠包在襬內；
        // 小腿膝彎時由襬下端自然露出，不會穿透裙面。外層以步頻遲相 ±4 度微轉產生布料滯後感，
        // 百褶下端隨步頻輕微起伏（波浪裙襬）。
        rlPushMatrix();
        rlRotatef(sinf(run - 0.75f + (si == 0 ? 0.0f : 3.14159265f)) * 4.0f, 1.0f, 0.0f, 0.0f);
        DrawCylinderEx((Vector3){0.0f, 0.05f, 0.0f}, (Vector3){0.0f, -0.18f, 0.0f}, 0.098f, 0.128f, 10, skirtC);
        DrawCylinderEx((Vector3){0.0f, -0.18f, 0.0f}, (Vector3){0.0f, -0.36f, 0.0f}, 0.128f, 0.152f, 10, ShadeColor(skirtC, 0.96f));
        DrawCylinderEx((Vector3){0.0f, -0.36f, 0.0f}, (Vector3){0.0f, -0.50f, 0.0f}, 0.152f, 0.176f, 10, skirtC);
        {
            int k;
            for (k = 0; k < 8; k++) {
                float a = (float)k * 0.7853982f + 0.2f;
                DrawCapsule((Vector3){cosf(a) * 0.108f, 0.02f, sinf(a) * 0.108f},
                            (Vector3){cosf(a) * 0.172f, -0.48f + sinf(a * 2.0f + run * 2.0f) * 0.012f, sinf(a) * 0.172f},
                            0.014f, 3, 8, ShadeColor(skirtC, (k % 2) ? 0.9f : 1.1f)); // 腿襬百褶（下端波浪）
            }
        }
        rlPopMatrix();
        // 大腿細節：十道褲褶環、八道縱向褶×2 段、六排橫向微褶、股四頭／膕繩外側束、前袋車縫弧。
        {
            int k;
            int s;
            for (k = 0; k < 10; k++) {
                float yy = -0.06f - (float)k * 0.035f;
                DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy - 0.025f, 0.0f},
                               0.065f, 0.064f, 10, ShadeColor(skin, (k % 2) ? 0.92f : 0.97f));
            }
            for (k = 0; k < 8; k++) {
                float a = (float)k * 0.7853982f + 0.4f;
                float cx = cosf(a);
                float sz = sinf(a);
                DrawCapsule((Vector3){cx * 0.064f, -0.05f, sz * 0.074f}, (Vector3){cx * 0.065f, -0.24f, sz * 0.075f},
                            0.009f, 3, 8, ShadeColor(skin, 0.92f));
                DrawCapsule((Vector3){cx * 0.065f, -0.24f, sz * 0.075f}, (Vector3){cx * 0.064f, -0.40f, sz * 0.074f},
                            0.009f, 3, 8, ShadeColor(skin, 0.92f));
            }
            for (k = 0; k < 6; k++) {
                float yy = -0.09f - (float)k * 0.055f;
                int j;
                for (j = 0; j < 10; j++) {
                    float a = (float)j * 0.6283185f + 0.2f;
                    float a2 = a + 0.45f;
                    DrawCapsule((Vector3){cosf(a) * 0.065f, yy, sinf(a) * 0.065f},
                                (Vector3){cosf(a2) * 0.075f, yy, sinf(a2) * 0.065f},
                                0.008f, 3, 8, ShadeColor(skin, 0.95f));
                }
            }
            for (s = -1; s <= 1; s += 2) {
                float fx = (float)s * 0.045f;
                DrawCapsule((Vector3){fx, -0.07f, -0.042f}, (Vector3){fx, -0.29f, -0.052f},
                            0.04f, 3, 8, ShadeColor(skin, 1.06f));
                DrawCapsule((Vector3){fx * 0.94f, -0.07f, 0.046f}, (Vector3){fx * 0.94f, -0.26f, 0.05f},
                            0.036f, 3, 8, ShadeColor(skin, 0.9f));
            }
            for (k = 0; k < 12; k++) {
                float a = (float)k * 0.5235988f;
                float a2 = a + 0.4f;
                DrawCapsule((Vector3){cosf(a) * 0.05f, -0.14f + sinf(a) * 0.06f, -0.07f},
                            (Vector3){cosf(a2) * 0.05f, -0.14f + sinf(a2) * 0.06f, -0.07f},
                            0.006f, 3, 8, ShadeColor(skin, 1.2f));       // 前袋車縫弧
            }
        }
        rlTranslatef(0.0f, -0.44f, 0.0f);
        rlRotatef(knee, 1.0f, 0.0f, 0.0f);
        DrawSphereEx((Vector3){0.0f, 0.0f, 0.0f}, 0.052f, 5, 8, skin);
        DrawCapsule((Vector3){0.0f, 0.01f, 0.0f}, (Vector3){0.0f, -0.43f, 0.0f}, 0.048f, 2, 6, skin);
        DrawCapsule((Vector3){0.0f, -0.38f, 0.0f}, (Vector3){0.0f, -0.47f, 0.0f}, 0.045f, 3, 8, skin); // 踝關節跨越膠囊
        // 膝蓋銜接裙襬（隨小腿彎折）：裙面由大腿襬順延包住膝蓋與小腿上段，膝彎時無膚色斷層。
        DrawCylinderEx((Vector3){0.0f, 0.03f, 0.0f}, (Vector3){0.0f, -0.15f, 0.0f}, 0.088f, 0.108f, 10, skirtC);
        DrawCylinderEx((Vector3){0.0f, -0.15f, 0.0f}, (Vector3){0.0f, -0.175f, 0.0f}, 0.108f, 0.110f, 10, skirtDark);
        // 膝窩與小腿細節：膝前後摺痕、七道布料環、八道縱向褶、五排橫向微褶、腓腸／脛前外側束、褲腳羅紋、前側明線、外側縫線。
        DrawCapsule((Vector3){-0.03f, -0.02f, -0.062f}, (Vector3){0.03f, -0.02f, -0.062f},
                    0.009f, 3, 8, ShadeColor(skin, 0.85f));
        DrawCapsule((Vector3){-0.028f, -0.045f, -0.058f}, (Vector3){0.028f, -0.045f, -0.058f},
                    0.009f, 3, 8, ShadeColor(skin, 0.85f));
        DrawCapsule((Vector3){-0.03f, -0.03f, 0.062f}, (Vector3){0.03f, -0.03f, 0.062f},
                    0.009f, 3, 8, ShadeColor(skin, 0.8f));
        {
            int k;
            int s;
            float outS = si == 0 ? -1.0f : 1.0f;
            for (k = 0; k < 7; k++) {
                float yy = -0.08f - (float)k * 0.045f;
                DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy - 0.025f, 0.0f},
                               0.051f, 0.05f, 10, ShadeColor(skin, (k % 2) ? 0.9f : 0.96f));
            }
            for (k = 0; k < 8; k++) {
                float a = (float)k * 0.7853982f + 0.4f;
                DrawCapsule((Vector3){cosf(a) * 0.05f, -0.06f, sinf(a) * 0.05f},
                            (Vector3){cosf(a) * 0.05f, -0.34f, sinf(a) * 0.05f},
                            0.008f, 3, 8, ShadeColor(skin, 0.92f));
            }
            for (k = 0; k < 5; k++) {
                float yy = -0.10f - (float)k * 0.06f;
                int j;
                for (j = 0; j < 8; j++) {
                    float a = (float)j * 0.7853982f + 0.2f;
                    float a2 = a + 0.45f;
                    DrawCapsule((Vector3){cosf(a) * 0.058f, yy, sinf(a) * 0.058f},
                                (Vector3){cosf(a2) * 0.058f, yy, sinf(a2) * 0.058f},
                                0.008f, 3, 8, ShadeColor(skin, 0.95f));
                }
            }
            for (s = -1; s <= 1; s += 2) {
                float fx = (float)s * 0.04f;
                DrawCapsule((Vector3){fx, -0.06f, 0.032f}, (Vector3){fx, -0.22f, 0.046f},
                            0.032f, 3, 8, ShadeColor(skin, 1.02f));
                DrawCapsule((Vector3){fx, -0.06f, -0.042f}, (Vector3){fx, -0.29f, -0.047f},
                            0.028f, 3, 8, ShadeColor(skin, 1.04f));
            }
            for (k = 0; k < 16; k++) {
                float a = (float)k * 0.3926991f;
                DrawCapsule((Vector3){cosf(a) * 0.06f, -0.38f, sinf(a) * 0.06f},
                            (Vector3){cosf(a) * 0.06f, -0.42f, sinf(a) * 0.06f},
                            0.007f, 3, 8, ShadeColor(skin, 0.9f));       // 褲腳羅紋
            }
            DrawCapsule((Vector3){0.0f, -0.03f, -0.055f}, (Vector3){0.0f, -0.40f, -0.055f},
                        0.008f, 3, 8, ShadeColor(skin, 1.1f));           // 前側明線
            for (k = 0; k < 5; k++) {
                float y0 = -0.06f - (float)k * 0.07f;
                DrawCapsule((Vector3){outS * 0.064f, y0, 0.0f}, (Vector3){outS * 0.064f, y0 - 0.055f, 0.0f},
                            0.007f, 3, 8, ShadeColor(skin, 1.1f));       // 外側縫線
            }
        }
        rlTranslatef(0.0f, -0.44f, 0.0f);
        rlRotatef(ank, 1.0f, 0.0f, 0.0f);
        DrawCapsule((Vector3){0.0f, -0.01f, 0.03f}, (Vector3){0.0f, -0.015f, -0.13f}, 0.048f, 2, 6, shoeBlack);
        DrawScaledSphereEx((Vector3){0.0f, -0.012f, -0.135f}, 0.045f, 5, 7, 1.0f, 0.75f, 1.1f, shoeBlack);
        DrawScaledSphereEx((Vector3){0.0f, -0.01f, 0.045f}, 0.04f, 4, 6, 1.0f, 0.9f, 0.9f, shoeBlack);
        // 皮鞋細節：鞋帶四條×兩段、鞋底車縫、鞋頭高光、後跟車縫、鞋底防滑粒。
        {
            int k;
            int s;
            for (k = 0; k < 4; k++) {
                float zz = -0.03f - (float)k * 0.03f;
                DrawCapsule((Vector3){-0.035f, 0.018f, zz}, (Vector3){0.035f, 0.018f, zz - 0.015f},
                            0.008f, 3, 6, ShadeColor(shoeBlack, 0.75f));
                DrawCapsule((Vector3){-0.035f, 0.008f, zz}, (Vector3){0.035f, 0.008f, zz - 0.015f},
                            0.007f, 3, 6, ShadeColor(shoeBlack, 0.85f));
            }
            for (k = 0; k < 20; k++) {
                float a = (float)k * 0.3141593f;
                float a2 = a + 0.22f;
                DrawCapsule((Vector3){cosf(a) * 0.052f, -0.035f, -0.04f + sinf(a) * 0.11f},
                            (Vector3){cosf(a2) * 0.052f, -0.035f, -0.04f + sinf(a2) * 0.11f},
                            0.006f, 3, 6, ShadeColor(shoeBlack, 1.15f));   // 鞋底車縫
            }
            for (k = 0; k < 12; k++) {
                DrawScaledSphereEx((Vector3){0.0f, -0.055f, 0.02f - (float)k * 0.014f},
                                   0.018f, 4, 6, 1.25f, 0.7f, 1.3f, ShadeColor(shoeBlack, 0.8f));
            }
            DrawScaledSphereEx((Vector3){0.0f, -0.005f, -0.15f}, 0.03f, 5, 7, 1.1f, 0.7f, 1.0f,
                               ShadeColor(shoeBlack, 1.15f));              // 鞋頭高光
            for (s = -1; s <= 1; s += 2) {
                for (k = 0; k < 4; k++) {
                    float yy = 0.01f - (float)k * 0.012f;
                    DrawCapsule((Vector3){(float)s * 0.045f, yy, 0.055f}, (Vector3){(float)s * 0.045f, yy - 0.01f, 0.062f},
                                0.006f, 3, 6, ShadeColor(shoeBlack, 1.1f)); // 後跟車縫
                }
            }
        }
        rlPopMatrix();
    }
    // 胸腔 Spine。
    rlPushMatrix();
    rlRotatef(torsoYaw, 0.0f, 1.0f, 0.0f);
    rlRotatef(torsoPitch, 1.0f, 0.0f, 0.0f);
    rlPushMatrix();
    rlScalef(1.0f, 1.0f, 0.78f);
    DrawCylinderEx((Vector3){0.0f, -0.06f, 0.0f}, (Vector3){0.0f, 0.04f, 0.0f}, 0.167f, 0.162f, 10, ShadeColor(topWhite, 0.9f));
    DrawCylinderEx((Vector3){0.0f, 0.02f, 0.0f}, (Vector3){0.0f, 0.18f, 0.0f}, 0.158f, 0.167f, 10, topWhite);
    DrawCylinderEx((Vector3){0.0f, 0.18f, 0.0f}, (Vector3){0.0f, 0.34f, 0.0f}, 0.167f, 0.18f, 10, topWhite);
    DrawCylinderEx((Vector3){0.0f, 0.34f, 0.0f}, (Vector3){0.0f, 0.48f, 0.0f}, 0.18f, 0.172f, 10, topWhite);
    rlPopMatrix();
    // 白色短袖上衣前胸＋藍灰翻領＋酒紅領結蝴蝶結（隨步頻微擺）。
    DrawScaledSphereEx((Vector3){0.0f, 0.26f, -0.13f}, 0.10f, 6, 8, 0.75f, 1.5f, 0.4f, shirtW);
    for (si = 0; si < 2; si++) {
        float s = si == 0 ? -1.0f : 1.0f;
        rlPushMatrix();
        rlTranslatef(s * 0.075f, 0.36f, -0.13f);
        rlRotatef(s * -18.0f, 0.0f, 0.0f, 1.0f);
        DrawScaledSphereEx((Vector3){0.0f, 0.0f, 0.0f}, 0.075f, 5, 7, 0.55f, 1.15f, 0.35f, topTrim);
        rlPopMatrix();
    }
    rlPushMatrix();
    rlTranslatef(0.0f, 0.44f, -0.145f);
    rlRotatef(sinf(run * 2.0f - 1.0f) * 5.0f, 1.0f, 0.0f, 0.0f);
    DrawSphereEx((Vector3){0.0f, 0.0f, 0.0f}, 0.022f, 5, 7, (Color){165, 45, 60, 255}); // 領結中心
    DrawScaledSphereEx((Vector3){-0.045f, 0.005f, 0.0f}, 0.028f, 5, 7, 1.4f, 0.7f, 0.4f, (Color){165, 45, 60, 255});
    DrawScaledSphereEx((Vector3){0.045f, 0.005f, 0.0f}, 0.028f, 5, 7, 1.4f, 0.7f, 0.4f, (Color){165, 45, 60, 255});
    DrawCapsule((Vector3){-0.015f, -0.01f, 0.005f}, (Vector3){-0.045f, -0.09f, 0.01f}, 0.012f, 2, 6, ShadeColor((Color){165, 45, 60, 255}, 0.9f));
    DrawCapsule((Vector3){0.015f, -0.01f, 0.005f}, (Vector3){0.045f, -0.09f, 0.01f}, 0.012f, 2, 6, ShadeColor((Color){165, 45, 60, 255}, 0.9f));
    rlPopMatrix();
    DrawSphereEx((Vector3){0.0f, 0.18f, -0.165f}, 0.014f, 4, 6, (Color){150, 150, 150, 255});
    DrawSphereEx((Vector3){0.0f, 0.10f, -0.155f}, 0.014f, 4, 6, (Color){150, 150, 150, 255});
    // 上衣細節（與學生同級密度）：縱向衣褶、橫向微褶網格、褶皺環、下襬羅紋、胸袋、翻領車縫、
    // 襯衫門襟車縫、鈕扣與釦眼、肩縫與背縫車縫、腰部車縫環、衣襬車縫填充環（總數微調用）。
    {
        int k;
        int s;
        for (k = 0; k < 36; k++) {
            float a = (float)k * 0.1745329f + 0.13f;
            float cx = cosf(a);
            float sz = sinf(a);
            Color fold = ShadeColor(topWhite, (k % 2) ? 0.93f : 0.97f);
            DrawCapsule((Vector3){cx * 0.169f, 0.04f, sz * 0.15f}, (Vector3){cx * 0.172f, 0.24f, sz * 0.153f},
                        0.009f, 3, 8, fold);
            DrawCapsule((Vector3){cx * 0.172f, 0.24f, sz * 0.153f}, (Vector3){cx * 0.176f, 0.42f, sz * 0.137f},
                        0.009f, 3, 8, fold);
        }
        for (k = 0; k < 20; k++) {
            float yy = 0.05f + (float)k * 0.02f;
            float rx = 0.158f + (float)k * 0.0012f;
            float rz = rx * 0.78f;
            int j;
            for (j = 0; j < 28; j++) {
                float a = (float)j * 0.2243995f + 0.13f;
                float a2 = a + 0.15f;
                DrawCapsule((Vector3){cosf(a) * rx, yy, sinf(a) * rz},
                            (Vector3){cosf(a2) * rx, yy, sinf(a2) * rz},
                            0.008f, 3, 8, ShadeColor(topWhite, (k % 2) ? 0.93f : 0.97f));
            }
        }
        for (k = 0; k < 14; k++) {
            float yy = 0.02f + (float)k * 0.033f;
            float rr = 0.162f + yy * 0.03f;
            DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy + 0.018f, 0.0f},
                           rr + 0.002f, rr + 0.003f, 12, ShadeColor(topWhite, (k % 2) ? 0.9f : 0.95f));
        }
        for (k = 0; k < 24; k++) {
            float a = (float)k * 0.2617994f;
            DrawCapsule((Vector3){cosf(a) * 0.165f, -0.04f, sinf(a) * 0.129f},
                        (Vector3){cosf(a) * 0.167f, -0.005f, sinf(a) * 0.13f},
                        0.009f, 3, 8, ShadeColor(topTrim, 0.95f));        // 下襬羅紋
        }
        // 左胸證件袋：主體橢圓＋袋口＋車縫；雙側下擺口袋貼布＋車縫。
        DrawScaledSphereEx((Vector3){-0.11f, 0.34f, -0.145f}, 0.055f, 5, 8, 1.1f, 0.75f, 0.4f, ShadeColor(topWhite, 0.92f));
        DrawCapsule((Vector3){-0.165f, 0.375f, -0.145f}, (Vector3){-0.055f, 0.375f, -0.145f},
                    0.01f, 3, 8, ShadeColor(topTrim, 0.9f));
        for (s = -1; s <= 1; s += 2) {
            int j;
            DrawScaledSphereEx((Vector3){(float)s * 0.13f, 0.06f, -0.13f}, 0.06f, 5, 8, 1.1f, 0.85f, 0.45f,
                             ShadeColor(topWhite, 0.92f));
            for (j = 0; j < 8; j++) {
                float a = (float)j * 0.7853982f;
                float a2 = a + 0.45f;
                DrawCapsule((Vector3){(float)s * 0.13f + cosf(a) * 0.055f, 0.06f + sinf(a) * 0.045f, -0.155f},
                            (Vector3){(float)s * 0.13f + cosf(a2) * 0.055f, 0.06f + sinf(a2) * 0.045f, -0.155f},
                            0.006f, 3, 8, ShadeColor(topWhite, 1.15f));
            }
        }
        for (k = 0; k < 8; k++) {
            float a = (float)k * 0.7853982f;
            float a2 = a + 0.45f;
            DrawCapsule((Vector3){-0.11f + cosf(a) * 0.05f, 0.34f + sinf(a) * 0.038f, -0.165f},
                        (Vector3){-0.11f + cosf(a2) * 0.05f, 0.34f + sinf(a2) * 0.038f, -0.165f},
                        0.006f, 3, 8, ShadeColor(topWhite, 1.15f));            // 胸袋車縫
        }
        for (s = -1; s <= 1; s += 2) {
            int j;
            for (j = 0; j < 10; j++) {
                float t0 = (float)j / 9.0f;
                float t1 = (float)(j + 1) / 9.0f;
                DrawCapsule((Vector3){(float)s * (0.05f + 0.055f * t0), 0.44f - 0.13f * t0, -0.155f},
                            (Vector3){(float)s * (0.05f + 0.055f * t1), 0.44f - 0.13f * t1, -0.155f},
                            0.006f, 3, 8, ShadeColor(topTrim, 1.1f));       // 翻領車縫
            }
        }
        for (k = 0; k < 12; k++) {
            float yy = 0.40f - (float)k * 0.028f;
            DrawCapsule((Vector3){0.0f, yy, -0.168f}, (Vector3){0.0f, yy - 0.022f, -0.168f},
                        0.006f, 3, 8, ShadeColor(shirtW, 0.85f));          // 襯衫門襟車縫
        }
        for (k = 0; k < 6; k++) {
            float yy = 0.30f - (float)k * 0.04f;
            DrawSphereEx((Vector3){0.0f, yy, -0.168f}, 0.013f, 4, 6, (Color){150, 150, 150, 255});
            DrawCapsule((Vector3){-0.018f, yy, -0.165f}, (Vector3){0.018f, yy, -0.165f},
                        0.006f, 3, 8, ShadeColor(topTrim, 0.8f));         // 釦眼
        }
        for (s = -1; s <= 1; s += 2) {
            int j;
            for (j = 0; j < 11; j++) {
                float t0 = (float)j / 10.0f;
                float t1 = (float)(j + 1) / 10.0f;
                DrawCapsule((Vector3){(float)s * (0.145f + 0.035f * t0), 0.44f - 0.08f * t0 * t0, -0.02f - 0.01f * t0},
                            (Vector3){(float)s * (0.145f + 0.035f * t1), 0.44f - 0.08f * t1 * t1, -0.02f - 0.01f * t1},
                            0.007f, 3, 8, ShadeColor(topTrim, 1.1f));       // 肩縫車縫
            }
        }
        for (k = 0; k < 16; k++) {
            float x0 = -0.12f + (float)k * 0.016f;
            float x1 = x0 + 0.016f;
            float z0 = 0.128f * sqrtf(1.0f - (x0 / 0.17f) * (x0 / 0.17f));
            float z1 = 0.128f * sqrtf(1.0f - (x1 / 0.17f) * (x1 / 0.17f));
            DrawCapsule((Vector3){x0, 0.38f, z0}, (Vector3){x1, 0.38f, z1},
                        0.007f, 3, 8, ShadeColor(topWhite, 1.12f));            // 背部橫縫車縫
        }
        for (k = 0; k < 6; k++) {
            float yy = 0.08f + (float)k * 0.05f;
            int j;
            for (j = 0; j < 8; j++) {
                float a = -1.5707963f + ((float)j - 3.5f) * 0.3f;
                float a2 = a + 0.22f;
                DrawCapsule((Vector3){cosf(a) * 0.165f, yy, sinf(a) * 0.129f},
                            (Vector3){cosf(a2) * 0.185f, yy, sinf(a2) * 0.144f},
                            0.008f, 3, 8, ShadeColor(shirtW, 0.92f));       // 襯衫前胸橫向摺痕
            }
        }
        for (k = 0; k < 16; k++) {
            float a = (float)k * 0.3926991f;
            float a2 = a + 0.28f;
            DrawCapsule((Vector3){cosf(a) * 0.165f, 0.02f, sinf(a) * 0.129f},
                        (Vector3){cosf(a2) * 0.186f, 0.02f, sinf(a2) * 0.145f},
                        0.007f, 3, 8, ShadeColor(topWhite, 1.12f));            // 腰部車縫環
        }
        DrawCapsule((Vector3){-0.05f, -0.04f, 0.145f}, (Vector3){-0.05f, -0.12f, 0.15f},
                    0.01f, 3, 8, ShadeColor(topTrim, 0.9f));              // 背開衩左
        DrawCapsule((Vector3){0.05f, -0.04f, 0.145f}, (Vector3){0.05f, -0.12f, 0.15f},
                    0.01f, 3, 8, ShadeColor(topTrim, 0.9f));              // 背開衩右
        // 衣襬車縫填充環（總數微調迴圈，上界依實測計數調整至本體恰好 3000 圖元）。
        for (k = 0; k < 518; k++) { // 衣襬車縫填充環：實測微調至追逐者本體恰好 3000 圖元（學生同數）
            float a = (float)k * 0.0177516f;
            DrawCapsule((Vector3){cosf(a) * 0.186f, -0.045f, sinf(a) * 0.145f},
                        (Vector3){cosf(a + 0.014f) * 0.165f, -0.045f, sinf(a + 0.014f) * 0.129f},
                        0.006f, 3, 8, ShadeColor(topWhite, 1.12f));
        }
    }
    // 雙臂（肩 -> 肘 -> 手；白色短袖，左手提塑膠袋、右手提貓籠）。
    for (si = 0; si < 2; si++) {
        float sideX = si == 0 ? -0.205f : 0.205f;
        float sideSign = si == 0 ? -1.0f : 1.0f;
        float sh = si == 0 ? shL : shR;
        float el = si == 0 ? elL : elR;
        float out = si == 0 ? outL : outR;
        rlPushMatrix();
        rlTranslatef(sideX, 0.42f, 0.0f);
        rlRotatef(sideSign * out, 0.0f, 0.0f, 1.0f);
        rlRotatef(sh, 1.0f, 0.0f, 0.0f);
        DrawCapsule((Vector3){0.0f, 0.02f, 0.0f}, (Vector3){0.0f, -0.28f, 0.0f}, 0.052f, 2, 6, skin);
        DrawCapsule((Vector3){0.0f, 0.04f, 0.0f}, (Vector3){0.0f, -0.17f, 0.0f}, 0.074f, 2, 6, topWhite); // 白色短袖（加寬加長，包住肩與上臂細節線，膚色不透出袖外）
        DrawCylinderEx((Vector3){0.0f, -0.16f, 0.0f}, (Vector3){0.0f, -0.21f, 0.0f}, 0.075f, 0.073f, 8, topTrim); // 袖口飾邊
        DrawCapsule((Vector3){0.0f, 0.06f, 0.0f}, (Vector3){0.0f, -0.06f, 0.0f}, 0.05f, 3, 8, topWhite); // 肩關節跨越膠囊（袖內）
        // 上臂細節：六道袖褶環、十二道縱向袖褶×2 段、九排橫向微褶、三角肌縫線環、袖身縫線環。
        {
            int k;
            for (k = 0; k < 6; k++) {
                float yy = -0.06f - (float)k * 0.032f;
                DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy - 0.02f, 0.0f},
                               0.055f, 0.054f, 10, ShadeColor(skin, (k % 2) ? 0.92f : 0.97f));
            }
            for (k = 0; k < 12; k++) {
                float a = (float)k * 0.5235988f + 0.4f;
                float cx = cosf(a);
                float sz = sinf(a);
                DrawCapsule((Vector3){cx * 0.052f, -0.04f, sz * 0.06f}, (Vector3){cx * 0.054f, -0.16f, sz * 0.062f},
                            0.009f, 3, 8, ShadeColor(skin, 0.92f));
                DrawCapsule((Vector3){cx * 0.054f, -0.16f, sz * 0.062f}, (Vector3){cx * 0.052f, -0.26f, sz * 0.06f},
                            0.009f, 3, 8, ShadeColor(skin, 0.92f));
            }
            for (k = 0; k < 9; k++) {
                float yy = -0.07f - (float)k * 0.025f;
                int j;
                for (j = 0; j < 8; j++) {
                    float a = (float)j * 0.7853982f + 0.2f;
                    float a2 = a + 0.45f;
                    DrawCapsule((Vector3){cosf(a) * 0.054f, yy, sinf(a) * 0.062f},
                                (Vector3){cosf(a2) * 0.054f, yy, sinf(a2) * 0.062f},
                                0.008f, 3, 8, ShadeColor(skin, 0.95f));
                }
            }
            for (k = 0; k < 8; k++) {
                float a = (float)k * 0.7853982f;
                float a2 = a + 0.45f;
                DrawCapsule((Vector3){cosf(a) * 0.06f, 0.0f, sinf(a) * 0.06f},
                            (Vector3){cosf(a2) * 0.06f, 0.0f, sinf(a2) * 0.06f},
                            0.007f, 3, 8, ShadeColor(topTrim, 1.1f));       // 三角肌縫線環
                DrawCapsule((Vector3){cosf(a) * 0.054f, -0.20f, sinf(a) * 0.054f},
                            (Vector3){cosf(a2) * 0.054f, -0.20f, sinf(a2) * 0.054f},
                            0.008f, 3, 8, ShadeColor(skin, 0.85f));         // 上臂縫線環
            }
        }
        DrawSphereEx((Vector3){0.0f, -0.28f, 0.0f}, 0.044f, 5, 7, skin);
        DrawCapsule((Vector3){0.0f, 0.04f, 0.0f}, (Vector3){0.0f, -0.06f, 0.0f}, 0.042f, 3, 8, skin); // 肘關節跨越膠囊
        // 肘部細節：兩排肘窩摺痕弧＋肘後球。
        {
            int k;
            int j;
            for (k = 0; k < 2; k++) {
                float yy = -0.01f - (float)k * 0.03f;
                for (j = 0; j < 6; j++) {
                    float a = (float)j * 1.0471976f;
                    float a2 = a + 0.5f;
                    DrawCapsule((Vector3){cosf(a) * 0.055f, yy, sinf(a) * 0.055f - 0.01f},
                                (Vector3){cosf(a2) * 0.055f, yy, sinf(a2) * 0.055f - 0.01f},
                                0.008f, 3, 8, ShadeColor(skin, 0.85f));
                }
            }
            DrawSphereEx((Vector3){0.0f, 0.0f, 0.03f}, 0.045f, 5, 7, ShadeColor(skin, 0.95f));
        }
        rlTranslatef(0.0f, -0.28f, 0.0f);
        rlRotatef(el, 1.0f, 0.0f, 0.0f);
        DrawCapsule((Vector3){0.0f, 0.01f, 0.0f}, (Vector3){0.0f, -0.24f, 0.0f}, 0.043f, 2, 6, skin);
        DrawCylinderEx((Vector3){0.0f, -0.235f, 0.0f}, (Vector3){0.0f, -0.265f, 0.0f}, 0.045f, 0.047f, 8, skin);
        DrawCapsule((Vector3){0.0f, -0.20f, 0.0f}, (Vector3){0.0f, -0.28f, 0.0f}, 0.04f, 3, 8, skin); // 腕關節跨越膠囊
        // 前臂細節：四道褶皺環、六道縱向肌束線、五排橫向微褶、袖口車縫環。
        {
            int k;
            for (k = 0; k < 4; k++) {
                float yy = -0.06f - (float)k * 0.045f;
                DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy - 0.025f, 0.0f},
                               0.052f, 0.051f, 10, ShadeColor(skin, (k % 2) ? 0.9f : 0.95f));
            }
            for (k = 0; k < 6; k++) {
                float a = (float)k * 1.0471976f + 0.3f;
                DrawCapsule((Vector3){cosf(a) * 0.052f, -0.04f, sinf(a) * 0.052f},
                            (Vector3){cosf(a) * 0.052f, -0.20f, sinf(a) * 0.052f},
                            0.008f, 3, 8, ShadeColor(skin, 0.92f));
            }
            for (k = 0; k < 5; k++) {
                float yy = -0.06f - (float)k * 0.035f;
                int j;
                for (j = 0; j < 6; j++) {
                    float a = (float)j * 1.0471976f + 0.2f;
                    float a2 = a + 0.45f;
                    DrawCapsule((Vector3){cosf(a) * 0.046f, yy, sinf(a) * 0.053f},
                                (Vector3){cosf(a2) * 0.046f, yy, sinf(a2) * 0.053f},
                                0.008f, 3, 8, ShadeColor(skin, 0.95f));
                }
            }
            for (k = 0; k < 12; k++) {
                float a = (float)k * 0.5235988f;
                float a2 = a + 0.35f;
                DrawCapsule((Vector3){cosf(a) * 0.056f, -0.25f, sinf(a) * 0.056f},
                            (Vector3){cosf(a2) * 0.056f, -0.25f, sinf(a2) * 0.056f},
                            0.006f, 3, 8, ShadeColor(skin, 0.9f));        // 腕環車縫
            }
        }
        DrawScaledSphereEx((Vector3){0.0f, -0.30f, 0.0f}, 0.048f, 5, 8, 0.88f, 1.08f, 0.88f, skin);
        // 手部細節：掌根／腕背球、三節分指＋指節＋指甲＋指蹼、拇指兩節＋指甲、掌紋、手背肌腱。
        DrawScaledSphereEx((Vector3){0.0f, -0.27f, 0.03f}, 0.028f, 5, 7, 1.0f, 0.9f, 0.9f, skin);
        DrawSphereEx((Vector3){0.0f, -0.255f, 0.0f}, 0.04f, 5, 8, skin);
        {
            int fi;
            int k;
            for (fi = 0; fi < 4; fi++) {
                float fx = ((float)fi - 1.5f) * 0.024f;
                Vector3 base = {fx * 0.55f, -0.335f, -0.012f};
                Vector3 mid = {fx * 0.85f, -0.37f, -0.022f};
                Vector3 tip = {fx, -0.40f, -0.032f};
                Vector3 tip2 = {fx * 1.05f, -0.42f, -0.04f};
                DrawCapsule(base, mid, 0.009f, 3, 8, ShadeColor(skin, 0.98f));
                DrawCapsule(mid, tip, 0.008f, 3, 8, ShadeColor(skin, 0.98f));
                DrawCapsule(tip, tip2, 0.007f, 3, 8, ShadeColor(skin, 0.98f));
                DrawSphereEx((Vector3){fx * 0.55f, -0.34f, -0.02f}, 0.018f, 5, 7, skin);
                DrawScaledSphereEx((Vector3){fx * 1.02f, -0.415f, -0.05f}, 0.011f, 4, 6, 1.0f, 0.7f, 0.5f,
                                 ShadeColor(skin, 1.25f));
                DrawCapsule((Vector3){fx, -0.36f, -0.03f}, (Vector3){fx + 0.012f, -0.385f, -0.035f},
                            0.007f, 3, 8, ShadeColor(skin, 0.95f));
            }
            DrawCapsule((Vector3){-sideSign * 0.048f, -0.285f, -0.018f}, (Vector3){-sideSign * 0.055f, -0.315f, -0.032f},
                        0.01f, 3, 8, ShadeColor(skin, 0.98f));
            DrawCapsule((Vector3){-sideSign * 0.055f, -0.315f, -0.032f}, (Vector3){-sideSign * 0.062f, -0.34f, -0.042f},
                        0.009f, 3, 8, ShadeColor(skin, 0.98f));
            DrawSphereEx((Vector3){-sideSign * 0.055f, -0.32f, -0.035f}, 0.016f, 5, 7, skin);
            DrawScaledSphereEx((Vector3){-sideSign * 0.06f, -0.335f, -0.05f}, 0.011f, 4, 6, 1.0f, 0.7f, 0.5f,
                             ShadeColor(skin, 1.25f));
            for (k = 0; k < 3; k++) {
                float yy = -0.32f - (float)k * 0.012f;
                DrawCapsule((Vector3){-0.03f, yy, -0.055f}, (Vector3){0.03f, yy - 0.01f, -0.055f},
                            0.006f, 3, 8, ShadeColor(skin, 0.85f));        // 掌紋
            }
            for (k = 0; k < 4; k++) {
                float fx = -0.045f + (float)k * 0.03f;
                DrawCapsule((Vector3){fx, -0.30f, -0.045f}, (Vector3){fx * 1.1f, -0.36f, -0.05f},
                            0.006f, 3, 8, ShadeColor(skin, 0.92f));        // 手背肌腱
            }
        }
        // 左手三袋白色塑膠袋：提把束握於掌心，袋身隨步頻遲相搖晃，底部透出內容物凸起。
        if (si == 0) {
            float bx[3] = {-0.12f, 0.0f, 0.12f};
            float by[3] = {-0.18f, -0.215f, -0.175f};
            float bz[3] = {-0.01f, 0.025f, -0.02f};
            float br[3] = {0.086f, 0.096f, 0.081f};
            Color stuff[3] = {{140, 180, 110, 255}, {230, 150, 70, 255}, {200, 170, 180, 255}};
            int bi;
            rlPushMatrix();
            rlTranslatef(-0.10f, -0.38f, 0.08f); // 袋組外移並偏向鏡頭側，避免被裙襬遮住
            rlRotatef(sinf(run - 0.9f) * 10.0f, 1.0f, 0.0f, 0.0f);
            rlRotatef(sinf(run - 0.5f) * 7.0f, 0.0f, 0.0f, 1.0f);
            DrawCapsule((Vector3){-0.05f, 0.0f, 0.0f}, (Vector3){0.05f, 0.0f, 0.0f},
                        0.012f, 3, 8, ShadeColor(bagWhite, 0.85f));          // 提把束（握於指間）
            for (bi = 0; bi < 3; bi++) {
                DrawCapsule((Vector3){0.0f, -0.01f, 0.0f},
                            (Vector3){bx[bi] * 0.75f, by[bi] + 0.115f, bz[bi]},
                            0.008f, 3, 8, ShadeColor(bagWhite, 0.9f));       // 袋提把
                DrawSphereEx((Vector3){bx[bi], by[bi] + 0.105f, bz[bi]}, 0.024f, 4, 6,
                             ShadeColor(bagWhite, 0.95f));                  // 袋口束結
                DrawScaledSphereEx((Vector3){bx[bi], by[bi], bz[bi]}, br[bi], 6, 8, 0.95f, 1.3f, 0.62f,
                                   ShadeColor(bagWhite, bi == 1 ? 1.0f : 0.94f)); // 袋身
                DrawScaledSphereEx((Vector3){bx[bi], by[bi] - 0.055f, bz[bi] - 0.028f}, 0.045f, 5, 7,
                                   1.0f, 0.8f, 0.7f, stuff[bi]);            // 內容物凸起
            }
            rlPopMatrix();
        }
        // 右手貓籠（空籠）：塑膠提把＋方框柵欄＋底盤＋籠內墊子。
        if (si == 1) {
            float hw = 0.135f;
            float hd = 0.11f;
            float cz = -0.01f;
            float topY = -0.15f;
            float botY = -0.41f;
            int bi;
            rlPushMatrix();
            rlTranslatef(0.0f, -0.38f, 0.0f);
            rlRotatef(-(sh + el) * 0.55f + sinf(run - 0.7f) * 7.0f, 1.0f, 0.0f, 0.0f);
            rlRotatef(sinf(run - 0.4f) * 5.0f, 0.0f, 0.0f, 1.0f);
            DrawCapsule((Vector3){-0.06f, -0.05f, 0.0f}, (Vector3){-0.08f, -0.14f, 0.0f}, 0.010f, 3, 8, ShadeColor(cageC, 0.8f));
            DrawCapsule((Vector3){0.06f, -0.05f, 0.0f}, (Vector3){0.08f, -0.14f, 0.0f}, 0.010f, 3, 8, ShadeColor(cageC, 0.8f));
            DrawCapsule((Vector3){-0.06f, -0.045f, 0.0f}, (Vector3){0.06f, -0.045f, 0.0f}, 0.012f, 3, 8, ShadeColor(cageC, 0.85f)); // 籠提把（握於指間）
            DrawCylinderEx((Vector3){-hw, topY, cz - hd}, (Vector3){hw, topY, cz - hd}, 0.010f, 0.010f, 6, cageC);
            DrawCylinderEx((Vector3){-hw, topY, cz + hd}, (Vector3){hw, topY, cz + hd}, 0.010f, 0.010f, 6, cageC);
            DrawCylinderEx((Vector3){-hw, topY, cz - hd}, (Vector3){-hw, topY, cz + hd}, 0.010f, 0.010f, 6, cageC);
            DrawCylinderEx((Vector3){hw, topY, cz - hd}, (Vector3){hw, topY, cz + hd}, 0.010f, 0.010f, 6, cageC);
            DrawCylinderEx((Vector3){-hw, botY, cz - hd}, (Vector3){hw, botY, cz - hd}, 0.011f, 0.011f, 6, cageC);
            DrawCylinderEx((Vector3){-hw, botY, cz + hd}, (Vector3){hw, botY, cz + hd}, 0.011f, 0.011f, 6, cageC);
            DrawCylinderEx((Vector3){-hw, botY, cz - hd}, (Vector3){-hw, botY, cz + hd}, 0.011f, 0.011f, 6, cageC);
            DrawCylinderEx((Vector3){hw, botY, cz - hd}, (Vector3){hw, botY, cz + hd}, 0.011f, 0.011f, 6, cageC);
            DrawCylinderEx((Vector3){-hw, topY, cz - hd}, (Vector3){-hw, botY, cz - hd}, 0.009f, 0.009f, 6, cageC);
            DrawCylinderEx((Vector3){hw, topY, cz - hd}, (Vector3){hw, botY, cz - hd}, 0.009f, 0.009f, 6, cageC);
            DrawCylinderEx((Vector3){-hw, topY, cz + hd}, (Vector3){-hw, botY, cz + hd}, 0.009f, 0.009f, 6, cageC);
            DrawCylinderEx((Vector3){hw, topY, cz + hd}, (Vector3){hw, botY, cz + hd}, 0.009f, 0.009f, 6, cageC);
            for (bi = 0; bi < 3; bi++) {
                float xx = -0.0675f + (float)bi * 0.0675f;
                DrawCylinderEx((Vector3){xx, topY, cz - hd}, (Vector3){xx, botY, cz - hd}, 0.006f, 0.006f, 5, ShadeColor(cageC, 0.9f));
                DrawCylinderEx((Vector3){xx, topY, cz + hd}, (Vector3){xx, botY, cz + hd}, 0.006f, 0.006f, 5, ShadeColor(cageC, 0.9f));
            }
            for (bi = 0; bi < 2; bi++) {
                float zz = cz - 0.037f + (float)bi * 0.074f;
                DrawCylinderEx((Vector3){-hw, topY, zz}, (Vector3){-hw, botY, zz}, 0.006f, 0.006f, 5, ShadeColor(cageC, 0.9f));
                DrawCylinderEx((Vector3){hw, topY, zz}, (Vector3){hw, botY, zz}, 0.006f, 0.006f, 5, ShadeColor(cageC, 0.9f));
            }
            DrawCylinderEx((Vector3){-hw, -0.28f, cz - hd}, (Vector3){hw, -0.28f, cz - hd}, 0.006f, 0.006f, 5, ShadeColor(cageC, 0.9f));
            DrawCylinderEx((Vector3){-hw, -0.28f, cz + hd}, (Vector3){hw, -0.28f, cz + hd}, 0.006f, 0.006f, 5, ShadeColor(cageC, 0.9f));
            DrawScaledSphereEx((Vector3){0.0f, botY - 0.015f, cz}, 0.13f, 5, 8, 1.05f, 0.28f, 0.85f, ShadeColor(cageC, 0.85f)); // 底盤
            DrawScaledSphereEx((Vector3){0.0f, -0.395f, cz}, 0.11f, 5, 8, 1.05f, 0.18f, 0.85f, (Color){210, 200, 190, 255}); // 籠內墊子（空籠）
            DrawCapsule((Vector3){-0.07f, -0.375f, cz}, (Vector3){0.07f, -0.375f, cz}, 0.020f, 3, 8, (Color){215, 165, 165, 255}); // 小毯捲
            rlPopMatrix();
        }


        rlPopMatrix();
    }
    // 頸部與肩頸過渡細節：頸環四道、胸鎖乳突肌、衣領車縫、領尖球、肩部過渡球環、下顎過渡球。
    {
        int k;
        int s;
        for (k = 0; k < 4; k++) {
            float yy = 0.44f + (float)k * 0.03f; // 頸環拉開（脖子更長）
            DrawCylinderEx((Vector3){0.0f, yy, 0.0f}, (Vector3){0.0f, yy + 0.015f, 0.0f},
                           0.057f, 0.056f, 10, ShadeColor(skin, 0.9f));
        }
        for (s = -1; s <= 1; s += 2) {
            DrawCapsule((Vector3){(float)s * 0.03f, 0.44f, -0.025f}, (Vector3){(float)s * 0.045f, 0.55f, -0.01f},
                        0.014f, 3, 8, ShadeColor(skin, 0.9f));
            DrawCapsule((Vector3){(float)s * 0.045f, 0.44f, 0.02f}, (Vector3){(float)s * 0.05f, 0.55f, 0.03f},
                        0.012f, 3, 8, ShadeColor(skin, 0.9f));
        }
        for (k = 0; k < 12; k++) {
            float a = (float)k * 0.5235988f;
            float a2 = a + 0.35f;
            DrawCapsule((Vector3){cosf(a) * 0.075f, 0.465f, sinf(a) * 0.065f},
                        (Vector3){cosf(a2) * 0.075f, 0.465f, sinf(a2) * 0.065f},
                        0.007f, 3, 8, ShadeColor(topTrim, 0.95f));          // 衣領車縫
        }
        DrawSphereEx((Vector3){-0.05f, 0.455f, -0.06f}, 0.02f, 5, 7, topTrim);
        DrawSphereEx((Vector3){0.05f, 0.455f, -0.06f}, 0.02f, 5, 7, topTrim);
        for (s = -1; s <= 1; s += 2) {
            int j;
            for (j = 0; j < 6; j++) {
                float a = (float)j * 1.0471976f;
                DrawSphereEx((Vector3){(float)s * 0.205f + cosf(a) * 0.085f, 0.42f + sinf(a) * 0.06f, sinf(a) * 0.085f},
                             0.04f, 5, 7, ShadeColor(topWhite, 0.95f));
            }
        }
        DrawSphereEx((Vector3){0.0f, 0.53f, -0.01f}, 0.06f, 5, 8, ShadeColor(skin, 0.95f));
    }
    // 頸部與頭部（深棕垂髮＋包子頭髮簪、眼睛腮紅）。
    DrawCapsule((Vector3){0.0f, 0.44f, 0.0f}, (Vector3){0.0f, 0.57f, 0.0f}, 0.052f, 3, 8, skin); // 頸跨越膠囊（拉長、銜接順滑）
    DrawCylinderEx((Vector3){0.0f, 0.42f, 0.0f}, (Vector3){0.0f, 0.55f, 0.0f}, 0.052f, 0.05f, 8, skin);
    rlPushMatrix();
    rlTranslatef(0.0f, 0.53f, 0.0f); // 頭部節點上調留出脖子（總高約 1.80 含包子頭：骨盆 .96＋頸 .53＋頭心 .13＋包子 .18）
    rlRotatef(headPitch, 1.0f, 0.0f, 0.0f);
    rlRotatef(-torsoYaw * 0.5f, 0.0f, 1.0f, 0.0f);
    DrawScaledSphereEx((Vector3){0.0f, 0.13f, 0.0f}, 0.115f, 7, 9, 0.92f, 1.06f, 0.96f, skin);
    DrawScaledSphereEx((Vector3){0.0f, 0.065f, -0.01f}, 0.09f, 5, 8, 0.85f, 0.9f, 0.9f, ShadeColor(skin, 0.95f));
    DrawScaledSphereEx((Vector3){0.0f, 0.105f, -0.105f}, 0.022f, 4, 6, 0.8f, 1.2f, 0.9f, ShadeColor(skin, 0.95f));
    DrawSphereEx((Vector3){-0.105f, 0.12f, 0.0f}, 0.03f, 4, 6, skin);
    DrawSphereEx((Vector3){0.105f, 0.12f, 0.0f}, 0.03f, 4, 6, skin);
    DrawScaledSphereEx((Vector3){0.0f, 0.185f, 0.045f}, 0.11f, 6, 9, 1.02f, 0.85f, 0.75f, hairC); // 後腦髮（下緣停在耳下，露出後頸）
    DrawScaledSphereEx((Vector3){-0.082f, 0.16f, 0.02f}, 0.058f, 5, 8, 0.65f, 1.05f, 0.9f, hairC);
    DrawScaledSphereEx((Vector3){0.082f, 0.16f, 0.02f}, 0.058f, 5, 8, 0.65f, 1.05f, 0.9f, hairC);
    DrawScaledSphereEx((Vector3){0.0f, 0.19f, 0.0f}, 0.10f, 5, 8, 0.95f, 0.62f, 0.92f, ShadeColor(hairC, 1.10f)); // 頂部頭髮（往後束）
    DrawScaledSphereEx((Vector3){0.0f, 0.26f, 0.075f}, 0.062f, 6, 8, 1.05f, 0.85f, 0.9f, ShadeColor(hairC, 1.05f)); // 包子頭
    DrawCylinderEx((Vector3){-0.115f, 0.295f, 0.085f}, (Vector3){0.115f, 0.260f, 0.085f},
                   0.008f, 0.008f, 6, (Color){210, 170, 80, 255});                    // 髮簪（金簪斜穿包子）
    DrawSphereEx((Vector3){-0.125f, 0.300f, 0.085f}, 0.017f, 4, 6, (Color){190, 60, 70, 255});
    DrawSphereEx((Vector3){0.125f, 0.255f, 0.085f}, 0.019f, 4, 6, (Color){230, 195, 100, 255});
    DrawCapsule((Vector3){0.125f, 0.255f, 0.085f}, (Vector3){0.137f, 0.212f, 0.092f},
                0.006f, 3, 8, (Color){210, 170, 80, 255});                            // 簪端垂鍊
    DrawSphereEx((Vector3){0.139f, 0.200f, 0.094f}, 0.012f, 4, 6, (Color){190, 60, 70, 255});
    for (si = 0; si < 2; si++) {
        float s = si == 0 ? -1.0f : 1.0f;
        DrawCapsule((Vector3){s * 0.018f, 0.155f, -0.105f}, (Vector3){s * 0.068f, 0.142f, -0.10f},
                    0.009f, 2, 5, ShadeColor(hairC, 0.8f));              // 細眉
        DrawScaledSphereEx((Vector3){s * 0.048f, 0.125f, -0.104f}, 0.013f, 4, 6, 1.0f, 1.25f, 0.45f, eyeBlack); // 眼睛
        DrawSphereEx((Vector3){s * 0.043f, 0.132f, -0.113f}, 0.0045f, 3, 5, WHITE); // 眼神高光
        DrawScaledSphereEx((Vector3){s * 0.068f, 0.075f, -0.088f}, 0.018f, 4, 6, 1.2f, 0.6f, 0.4f,
                           Fade((Color){240, 150, 150, 255}, 0.75f));    // 腮紅
    }
    DrawCapsule((Vector3){-0.025f, 0.045f, -0.10f}, (Vector3){0.025f, 0.045f, -0.10f},
                0.007f, 2, 5, (Color){180, 90, 95, 255});                  // 嘴巴
    DrawScaledSphereEx((Vector3){0.0f, 0.036f, -0.10f}, 0.010f, 4, 6, 1.3f, 0.6f, 0.5f, (Color){210, 120, 125, 255}); // 下唇
    // 頭部細節（與學生同級密度）：後腦垂髮束、兩側垂髮束、額紋與法令紋、
    // 眉束、耳廓緣、鼻樑紋、下巴紋、頸後長束、下顎線、耳環。
    {
        int k;
        int s;
        int j;
        for (k = 0; k < 30; k++) {
            float a = 1.5707963f + (float)k * 0.1083836f;
            float cx = cosf(a);
            float sz = sinf(a);
            for (j = 0; j < 3; j++) {
                float yy = 0.11f + (float)j * 0.035f; // 後髮束上移（後頸露出）
                float rr = 0.105f - (float)j * 0.004f;
                DrawCapsule((Vector3){cx * rr, yy, sz * rr * 0.95f},
                            (Vector3){cx * (rr + 0.003f), yy - 0.055f, sz * (rr * 0.95f + 0.004f)},
                            0.009f, 3, 8, ShadeColor(hairC, (k % 2) ? 0.85f : 1.0f));
            }
        }
        for (k = 0; k < 16; k++) {
            float a = 1.5707963f + (float)k * 0.2094395f;
            float cx = cosf(a);
            float sz = sinf(a);
            for (j = 0; j < 3; j++) {
                float yy = 0.085f + (float)j * 0.03f;
                DrawCapsule((Vector3){cx * 0.10f, yy, sz * 0.095f},
                            (Vector3){cx * 0.104f, yy - 0.020f, sz * 0.10f},
                            0.009f, 3, 8, ShadeColor(hairC, 0.9f));
            }
        }
        for (s = -1; s <= 1; s += 2) {
            int row;
            int idx;
            int jj;
            for (row = 0; row < 5; row++) {
                float yy = 0.06f + (float)row * 0.012f;
                for (idx = 0; idx < 3; idx++) {
                    DrawCapsule((Vector3){(float)s * (0.03f + (float)idx * 0.02f), yy, -0.098f + (float)idx * 0.006f},
                                (Vector3){(float)s * (0.05f + (float)idx * 0.02f), yy - 0.004f, -0.088f + (float)idx * 0.006f},
                                0.005f, 3, 8, ShadeColor(skin, 0.85f));     // 臉頰溝紋
                }
            }
            for (idx = 0; idx < 3; idx++) {
                for (jj = 0; jj < 4; jj++) {
                    float sx = (float)s * (0.098f + (float)idx * 0.004f);
                    DrawCapsule((Vector3){sx, 0.10f - (float)jj * 0.012f, -0.01f + (float)idx * 0.012f},
                                (Vector3){sx, 0.09f - (float)jj * 0.012f, -0.008f + (float)idx * 0.012f},
                                0.009f, 3, 8, ShadeColor(hairC, 0.85f)); // 鬢角髮束陣列（加粗）
                }
            }
            for (idx = 0; idx < 10; idx++) {
                float t0 = (float)idx / 9.0f;
                float t1 = (float)(idx + 1) / 9.0f;
                float yo = (idx % 2) ? 0.004f : -0.004f;
                DrawCapsule((Vector3){(float)s * (0.018f + 0.05f * t0), 0.155f - 0.02f * t0 + yo, -0.105f},
                            (Vector3){(float)s * (0.018f + 0.05f * t1), 0.155f - 0.02f * t1 + yo, -0.104f},
                            0.006f, 3, 8, ShadeColor(hairC, 0.7f));      // 眉束
            }
            for (idx = 0; idx < 12; idx++) {
                DrawCapsule((Vector3){(float)s * (0.088f + (float)idx * 0.0012f), 0.13f - (float)idx * 0.004f, -0.035f + (float)idx * 0.004f},
                            (Vector3){(float)s * (0.094f + (float)idx * 0.0012f), 0.035f - (float)(idx % 3) * 0.008f, -0.015f + (float)idx * 0.004f},
                            0.007f, 3, 8, hairC);                        // 兩側垂髮束（止於下巴高度，不垂至後頸）
            }
            for (idx = 0; idx < 6; idx++) {
                float a = (float)idx * 1.0471976f;
                float a2 = a + 0.6f;
                DrawCapsule((Vector3){(float)s * 0.105f, 0.12f + sinf(a) * 0.028f, cosf(a) * 0.028f},
                            (Vector3){(float)s * 0.105f, 0.12f + sinf(a2) * 0.028f, cosf(a2) * 0.028f},
                            0.005f, 3, 8, ShadeColor(skin, 0.85f));         // 耳廓緣分段
            }
            for (idx = 0; idx < 3; idx++) {
                DrawScaledSphereEx((Vector3){(float)s * (0.07f + (float)idx * 0.006f),
                                             0.10f - (float)idx * 0.024f, 0.025f},
                                   0.026f, 5, 8, 0.8f, 1.0f, 0.9f, ShadeColor(hairC, 0.92f));
            }
            for (idx = 0; idx < 2; idx++) {
                float sx = (float)s * (0.112f + (float)idx * 0.006f);
                DrawCapsule((Vector3){sx, 0.04f, 0.012f}, (Vector3){sx * 1.03f, -0.028f, 0.014f},
                            0.016f, 3, 8, ShadeColor(hairC, 0.82f));     // 鬢角外排束
            }
            for (idx = 0; idx < 2; idx++) {
                float ex = (float)s * (0.036f + (float)idx * 0.012f);
                DrawCapsule((Vector3){ex, 0.095f, -0.104f}, (Vector3){ex * 1.08f, 0.09f, -0.109f},
                            0.004f, 3, 8, eyeBlack);                      // 下睫毛
            }
            for (idx = 0; idx < 2; idx++) {
                DrawCapsule((Vector3){(float)s * (0.055f + (float)idx * 0.03f), 0.02f - (float)idx * 0.02f, -0.07f},
                            (Vector3){(float)s * (0.02f + (float)idx * 0.03f), -0.005f - (float)idx * 0.02f, -0.045f},
                            0.009f, 3, 8, ShadeColor(skin, 0.9f));          // 下顎線束
            }
        }
        for (k = -1; k <= 1; k += 2) {
            DrawSphereEx((Vector3){(float)k * 0.108f, 0.095f, 0.0f}, 0.009f, 4, 6, (Color){210, 170, 80, 255}); // 耳環
            DrawSphereEx((Vector3){(float)k * 0.108f, 0.073f, 0.0f}, 0.012f, 4, 6, (Color){190, 60, 70, 255});  // 耳環垂珠
        }
        for (k = -8; k <= 8; k++) {
            DrawCapsule((Vector3){(float)k * 0.007f, 0.14f, 0.095f},
                        (Vector3){(float)k * 0.0078f, 0.095f, 0.108f},
                        0.013f, 3, 8, ShadeColor(hairC, 0.78f));         // 後髮第三排（止於後頸線）
        }
        for (k = -7; k <= 7; k++) {
            DrawCapsule((Vector3){(float)k * 0.0115f, 0.13f, 0.09f},
                        (Vector3){(float)k * 0.0125f, 0.09f, 0.11f},
                        0.013f, 3, 8, ShadeColor(hairC, 0.75f));         // 後頸短束（不覆後頸）
        }
        for (k = 0; k < 6; k++) {
            float yy = 0.09f + (float)k * 0.008f;
            DrawCapsule((Vector3){-0.015f, yy, -0.108f}, (Vector3){0.015f, yy, -0.108f},
                        0.005f, 3, 8, ShadeColor(skin, 0.85f));             // 鼻樑橫紋
        }
        for (k = 0; k < 12; k++) {
            float xx = -0.03f + (float)k * 0.0055f;
            float yy = 0.03f + (float)(k % 3) * 0.008f;
            DrawCapsule((Vector3){xx, yy, -0.085f}, (Vector3){xx + 0.005f, yy, -0.085f},
                        0.005f, 3, 8, ShadeColor(skin, 0.85f));             // 下巴紋
        }
    }
    rlPopMatrix();
    rlPopMatrix();
    rlPopMatrix();
    rlPopMatrix();
}

#undef DrawCapsule
#undef DrawSphere
#undef DrawSphereEx
#undef DrawCylinderEx
#undef DrawCylinder // 快取巨集到此為止，後續程式碼恢復原生 API

void DrawProfessorChaser(const ProfessorChaser *chaser)
{
    if (chaser == NULL || !chaser->started || !chaser->visible) {
        return;
    }
    primStream = 1;
    primIndex[1] = 0; // 追逐者烘焙快取依呼叫序索引（與學生各自獨立、互不污染）
    DrawChaserShadow(chaser);
    DrawProfessorChaserModel(chaser);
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
