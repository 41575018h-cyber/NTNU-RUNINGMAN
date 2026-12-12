#include "ui.h"

void DrawUI(const Game *game)
{
    // raylib 預設字型使用英文；正式中文介面待載入中文字型。
    DrawText("NTNU-RUNINGMAN", 20, 20, 26, DARKBLUE);
    DrawText(TextFormat("Speed: %.1f m/s", game->speed), 20, 56, 20, DARKBLUE);
    DrawText("ESC: Exit", 20, 84, 20, DARKBLUE);
}
