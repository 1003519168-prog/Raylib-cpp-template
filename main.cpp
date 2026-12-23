#include "raylib.h"
#define RAYGUI_IMPLEMENTATION
#include "raygui.h"

int main() {
    SetConfigFlags(FLAG_WINDOW_HIGHDPI | FLAG_MSAA_4X_HINT);
    InitWindow(800, 600, "raylib 3D + GUI");
    SetTargetFPS(60);

    // Multiples of 10 keep the built-in font crisp (no blur, no .ttf needed)
    GuiSetStyle(DEFAULT, TEXT_SIZE, 20);
    GuiSetStyle(DEFAULT, BASE_COLOR_NORMAL, 0x2b2b2bff);
    GuiSetStyle(DEFAULT, TEXT_COLOR_NORMAL, 0xffffffff);
    GuiSetStyle(DEFAULT, BORDER_COLOR_NORMAL, 0x555555ff);

    Camera3D cam = { 0 };
    cam.position = { 4.0f, 4.0f, 4.0f };
    cam.target = { 0.0f, 0.0f, 0.0f };
    cam.up = { 0.0f, 1.0f, 0.0f };
    cam.fovy = 45.0f;
    cam.projection = CAMERA_PERSPECTIVE;

    int score = 0;

    while (!WindowShouldClose()) {
        UpdateCamera(&cam, CAMERA_ORBITAL);

        BeginDrawing();
        ClearBackground({ 24, 24, 28, 255 });

        BeginMode3D(cam);
            DrawGrid(10, 1.0f);
            DrawCube({ 0.0f, 1.0f, 0.0f }, 2.0f, 2.0f, 2.0f, { 235, 87, 87, 255 });
            DrawCubeWires({ 0.0f, 1.0f, 0.0f }, 2.0f, 2.0f, 2.0f, WHITE);
        EndMode3D();

        DrawText(TextFormat("Score: %i", score), 20, 20, 30, WHITE);
        if (GuiButton({ 20, 65, 160, 44 }, "Score +1")) {
            score++;
        }

        EndDrawing();
    }

    CloseWindow();
    return 0;
}
