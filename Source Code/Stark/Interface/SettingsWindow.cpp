#include "pch.h"
#include "SettingsWindow.h"
#include "GameInfo.h"
#include "../ImGui/imgui.h"
#include "../ImGui/imgui_impl_dx11.h"
#include "../ImGui/imgui_impl_win32.h"
#include <d3d11.h>
#include <dwmapi.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include <cstdlib>
#include <iterator>
#pragma comment(lib, "d3d11.lib")

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace SettingsWindow
{
    static constexpr float Wide = 960.f, High = 664.f, Side = 28.f;
    static bool bClosed = false;

    static const ImU32 Back = IM_COL32(10, 10, 11, 255), Dark = IM_COL32(28, 28, 31, 255), DarkOver = IM_COL32(41, 41, 45, 255), Line = IM_COL32(32, 32, 35, 255);
    static const ImU32 White = IM_COL32(250, 250, 250, 255), Black = IM_COL32(10, 10, 11, 255), Grey = IM_COL32(152, 152, 158, 255), OnWhite = IM_COL32(92, 92, 98, 255);

    static ImFont* Plain = nullptr;
    static ImFont* Strong = nullptr;
    static float S = 1.f;
    static float Dt = 0.f;
    static float Alpha = 1.f;
    static float Sweep = -1.f;
    static float Blur = 0.f;
    static bool bMoves = true;
    static ImU32 Accent;

    static ImVec2 At(float X, float Y) { return ImVec2(X * S, Y * S); }
    static ImU32 Ink(ImU32 Color) { return (Color & 0x00ffffffu) | ((ImU32)((float)(Color >> 24) * Alpha) << 24); }
    static ImU32 Mix(ImU32 A, ImU32 B, float T)
    {
        T = std::clamp(T, 0.f, 1.f);
        ImU32 Out = 0;
        for (int Shift = 0; Shift < 32; Shift += 8)
            Out |= (ImU32)((float)((A >> Shift) & 255) + ((float)((B >> Shift) & 255) - (float)((A >> Shift) & 255)) * T + 0.5f) << Shift;
        return Out;
    }

    struct FSpring { float X = 0.f, V = 0.f; };
    static std::map<std::string, FSpring> Springs;

    static float Spring(const std::string& Id, float Goal, float Stiff = 420.f, float Damping = 1.f)
    {
        auto Known = Springs.find(Id);
        if (Known == Springs.end())
            Known = Springs.emplace(Id, FSpring{ Goal, 0.f }).first;
        auto& P = Known->second;
        if (!bMoves)
            P = { Goal, 0.f };
        float Rest = (std::min)(Dt, 0.05f);
        while (Rest > 0.f)
        {
            const float Step = (std::min)(Rest, 0.004f);
            P.V += ((Goal - P.X) * Stiff - P.V * 2.f * Damping * sqrtf(Stiff)) * Step;
            P.X += P.V * Step;
            Rest -= Step;
        }
        if (fabsf(Goal - P.X) < 0.0005f && fabsf(P.V) < 0.005f)
            P = { Goal, 0.f };
        return P.X;
    }

    struct FSpan { float From, To; };
    static FSpan Slide(const std::string& Id, float From, float To)
    {
        const bool bRight = Springs.count(Id + "a") && From > Springs[Id + "a"].X;
        return { Spring(Id + "a", From, bRight ? 260.f : 700.f, 0.86f), Spring(Id + "b", To, bRight ? 700.f : 260.f, 0.86f) };
    }

    static LRESULT WINAPI Proc(HWND Window, UINT Message, WPARAM W, LPARAM L)
    {
        if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(Window, Message, W, L))
            return true;
        if (Message == WM_CLOSE)
        {
            bClosed = true;
            return 0;
        }
        if (Message == WM_SYSCOMMAND && (W & 0xfff0) == SC_KEYMENU)
            return 0;
        return DefWindowProcW(Window, Message, W, L);
    }

    static ImFont* Font(const char* File)
    {
        char Windows[MAX_PATH] = {};
        GetWindowsDirectoryA(Windows, MAX_PATH);
        const std::string Path = std::string(Windows) + "\\Fonts\\" + File;
        return GetFileAttributesA(Path.c_str()) != INVALID_FILE_ATTRIBUTES ? ImGui::GetIO().Fonts->AddFontFromFileTTF(Path.c_str(), 18.f) : nullptr;
    }

    static float Tight(ImFont* Which, float Size) { return Which == Strong ? -0.036f * Size - 0.1f : -0.008f * Size; }

    static const char* NextLetter(const char* C)
    {
        C++;
        while ((*C & 0xC0) == 0x80)
            C++;
        return C;
    }

    static float Letters(ImFont* Which, float Real, const char* What, const char* End, ImDrawList* Draw = nullptr, float X = 0.f, float Y = 0.f, ImU32 Color = 0)
    {
        const float Start = X, Whole = Draw && Sweep >= 0.f ? Letters(Which, Real, What, End) : 0.f;
        for (const char* C = What; C < End;)
        {
            const char* Next = NextLetter(C);
            if (Draw && *C != ' ')
            {
                ImU32 Here = Color;
                if (Whole > 0.f)
                {
                    const float Far = ((X - Start) / Whole - (Sweep * 1.6f - 0.3f)) / 0.22f;
                    Here = (Color & 0x00ffffffu) | ((ImU32)((float)(Color >> 24) * (0.58f + 0.42f * expf(-Far * Far))) << 24);
                }
                Draw->AddText(Which, Real, ImVec2(X, Y), Here, C, Next);
            }
            X += Which->CalcTextSizeA(Real, 10000.f, 0.f, C, Next).x + (Next < End ? Tight(Which, Real) : 0.f);
            C = Next;
        }
        return X - Start;
    }

    static float Text(ImFont* Which, float Size, float X1, float Y1, float X2, float Y2, int Where, ImU32 Color, const std::string& What)
    {
        const char *From = What.c_str(), *End = From + What.size();
        float Real = Size * S, Took = Letters(Which, Real, From, End);
        if (Took > (X2 - X1) * S)
        {
            Real *= (X2 - X1) * S / Took;
            Took = Letters(Which, Real, From, End);
        }
        const float X = Where < 0 ? X1 * S : Where > 0 ? X2 * S - Took : ((X1 + X2) * S - Took) * 0.5f;
        const float Y = ((Y1 + Y2) * S - Real) * 0.5f;
        if (Blur < 0.15f)
            Letters(Which, Real, From, End, ImGui::GetWindowDrawList(), X, floorf(Y), Ink(Color));
        else
        {
            const float Before = Alpha;
            const auto Put = [&](float Share, float Far, float Angle)
            {
                Alpha = Before * Share;
                Letters(Which, Real, From, End, ImGui::GetWindowDrawList(), X + cosf(Angle) * Far * S, Y + sinf(Angle) * Far * S, Ink(Color));
            };
            Put(0.16f, 0.f, 0.f);
            for (int i = 0; i < 6; i++)
                Put(0.12f, Blur * 0.45f, 1.0472f * (float)i);
            for (int i = 0; i < 10; i++)
                Put(0.07f, Blur * 0.95f, 0.6283f * (float)i + 0.3f);
            Alpha = Before;
        }
        return Took / S;
    }

    static void Lines(ImFont* Which, float Size, float X1, float Y1, float X2, ImU32 Color, const std::string& What)
    {
        std::string Now, Word;
        float Y = Y1;
        auto Put = [&]() { Text(Which, Size, X1, Y, X2 + 40, Y + Size * 1.3f, -1, Color, Now); Y += Size * 1.3f; Now.clear(); };
        for (size_t i = 0; i <= What.size(); i++)
        {
            if (i < What.size() && What[i] != ' ')
            {
                Word += What[i];
                continue;
            }
            const std::string Longer = Now.empty() ? Word : Now + " " + Word;
            if (!Now.empty() && Letters(Which, Size * S, Longer.c_str(), Longer.c_str() + Longer.size()) > (X2 - X1) * S)
            {
                Put();
                Now = Word;
            }
            else
                Now = Longer;
            Word.clear();
        }
        if (!Now.empty())
            Put();
    }

    struct FSwap { std::string Old, New; float T = 1.f; int Frame = -1; };
    static std::map<std::string, FSwap> Swaps;

    static void Swap(const std::string& Id, ImFont* Which, float Size, float X1, float Y1, float X2, float Y2, int Where, ImU32 Color, const std::string& What)
    {
        auto Known = Swaps.find(Id);
        if (Known == Swaps.end())
            Known = Swaps.emplace(Id, FSwap{ What, What }).first;
        auto& W = Known->second;
        if (W.Frame != ImGui::GetFrameCount())
        {
            W.Frame = ImGui::GetFrameCount();
            W.T = bMoves ? (std::min)(1.f, W.T + Dt / 0.30f) : 1.f;
            if (W.New != What)
                W = { W.New, What, bMoves ? 0.f : 1.f, W.Frame };
        }
        const float Before = Alpha, Soft = Blur;
        if (W.T < 0.45f)
        {
            const float P = W.T / 0.45f;
            Alpha = Before * (1.f - P);
            Blur = Soft + 5.f * P;
            Text(Which, Size, X1, Y1 - 5.f * P, X2, Y2 - 5.f * P, Where, Color, W.Old);
        }
        else
        {
            const float P = 1.f - (W.T - 0.45f) / 0.55f;
            Alpha = Before * (1.f - P);
            Blur = Soft + 5.f * P;
            Text(Which, Size, X1, Y1 + 5.f * P, X2, Y2 + 5.f * P, Where, Color, W.New);
        }
        Alpha = Before;
        Blur = Soft;
    }

    struct FDigit { char Old = ' ', New = ' '; float T = 1.f; bool bUp = true; };
    struct FNumber { std::string Shown; int Value = 0; std::vector<FDigit> Digits; int Frame = -1; };
    static std::map<std::string, FNumber> Numbers;

    static void Number(const std::string& Id, float Size, float Y1, float X2, float Y2, ImU32 Color, int Value, const char* After = "")
    {
        const std::string Now = std::to_string(Value);
        const bool bFirst = !Numbers.count(Id);
        auto& N = Numbers[Id];
        if (N.Frame != ImGui::GetFrameCount())
        {
            N.Frame = ImGui::GetFrameCount();
            for (auto& D : N.Digits)
                D.T = (std::min)(1.f, D.T + Dt / 0.26f);
            if (N.Shown != Now)
            {
                const bool bUp = Value > N.Value;
                if (N.Digits.size() < Now.size())
                    N.Digits.resize(Now.size());
                for (size_t i = 0; i < N.Digits.size(); i++)
                {
                    auto& D = N.Digits[i];
                    const char New = i < Now.size() ? Now[Now.size() - 1 - i] : ' ';
                    if (New == D.New)
                        continue;
                    if (bFirst || !bMoves)
                        D = { New, New, 1.f, bUp };
                    else if (D.T > 0.f && D.T < 0.55f)
                        D.New = New;
                    else
                        D = { D.New, New, -0.14f * (float)i, bUp };
                }
                N.Shown = Now;
                N.Value = Value;
            }
        }
        float X = X2;
        if (*After)
            X -= Text(Strong, Size, X2 - 100, Y1, X2, Y2, 1, Color, After) + Size * 0.12f;
        const float Before = Alpha, Soft = Blur, One = Letters(Strong, Size * S, "0", "0" + 1) / S;
        for (auto& D : N.Digits)
        {
            const float T = std::clamp(D.T, 0.f, 1.f), P = 1.f - powf(1.f - T, 3.f), Way = D.bUp ? 1.f : -1.f, Far = Size * 0.62f;
            if (P < 1.f && D.Old != ' ')
            {
                Alpha = Before * (1.f - P);
                Blur = Soft + 4.f * P;
                Text(Strong, Size, X - One - 4, Y1 - Way * Far * P, X, Y2 - Way * Far * P, 1, Color, std::string(1, D.Old));
            }
            if (P > 0.f && D.New != ' ')
            {
                Alpha = Before * P;
                Blur = Soft + 4.f * (1.f - P);
                Text(Strong, Size, X - One - 4, Y1 + Way * Far * (1.f - P), X, Y2 + Way * Far * (1.f - P), 1, Color, std::string(1, D.New));
            }
            X -= One + Tight(Strong, Size * S) / S;
        }
        Alpha = Before;
        Blur = Soft;
    }

    static std::map<std::string, float> Shakes;
    static float Shake(const std::string& Id)
    {
        auto Known = Shakes.find(Id);
        if (Known == Shakes.end() || !bMoves)
            return 0.f;
        Known->second += Dt;
        const float T = Known->second;
        if (T > 0.55f)
        {
            Shakes.erase(Known);
            return 0.f;
        }
        return 8.f * expf(-6.f * T) * sinf(T * 40.f);
    }

    static std::string ToastText;
    static float ToastLeft = 0.f;
    static void Toast(const std::string& What)
    {
        ToastText = What;
        ToastLeft = 2.6f;
    }

    static void Tick(float X, float Y, float Size, float Share, ImU32 Color, float Thick)
    {
        if (Share <= 0.01f)
            return;
        const ImVec2 P[3] = { At(X - Size * 0.50f, Y + Size * 0.02f), At(X - Size * 0.14f, Y + Size * 0.38f), At(X + Size * 0.52f, Y - Size * 0.36f) };
        const float First = 0.36f;
        auto Between = [](ImVec2 A, ImVec2 B, float T) { return ImVec2(A.x + (B.x - A.x) * T, A.y + (B.y - A.y) * T); };
        ImVec2 Path[3] = { P[0], Between(P[0], P[1], (std::min)(1.f, Share / First)), P[1] };
        int Count = 2;
        if (Share > First)
            Path[Count++] = Between(P[1], P[2], (std::min)(1.f, (Share - First) / (1.f - First)));
        auto Draw = ImGui::GetWindowDrawList();
        Draw->AddPolyline(Path, Count, Ink(Color), 0, Thick * S);
        for (int i = 0; i < Count; i += Count - 1)
            Draw->AddCircleFilled(i == 0 ? Path[0] : Path[Count - 1], Thick * 0.5f * S, Ink(Color), 12);
    }

    struct FPaper { float X, Y, VX, VY, Turn, Spin, Size; ImU32 Color; bool bLanded; };
    static std::vector<FPaper> Papers;
    static void Burst(float X, float Y, float Wide1)
    {
        const ImU32 Colors[5] = { Accent, IM_COL32(250, 250, 250, 255), IM_COL32(255, 196, 46, 255), IM_COL32(64, 156, 255, 255), IM_COL32(60, 200, 120, 255) };
        auto Any = [](float A, float B) { return A + (B - A) * (float)rand() / (float)RAND_MAX; };
        for (int i = 0; i < 110; i++)
            Papers.push_back({ X + Any(-0.3f, 0.3f) * Wide1, Y - 2.f, Any(-430.f, 430.f), Any(-980.f, -330.f), Any(0.f, 6.f), Any(-11.f, 11.f), Any(3.2f, 6.2f), Colors[i % 5], false });
    }
    static void DrawPapers(float X1, float X2, float Ground)
    {
        auto Draw = ImGui::GetWindowDrawList();
        for (auto& P : Papers)
        {
            if (!P.bLanded)
            {
                P.VY += 2300.f * Dt;
                P.VX *= 1.f - 1.4f * Dt;
                P.X += P.VX * Dt;
                P.Y += P.VY * Dt;
                P.Turn += P.Spin * Dt;
                if (P.VY > 0.f && P.Y > Ground - 2.f && P.Y < Ground + 34.f && P.X > X1 + 8 && P.X < X2 - 8)
                {
                    P.Y = Ground - 1.5f;
                    if (P.VY < 260.f)
                        P.bLanded = true;
                    P.VY *= -0.24f;
                    P.VX *= 0.4f;
                    P.Spin *= 0.3f;
                }
            }
            const float C = cosf(P.Turn) * P.Size, N = sinf(P.Turn) * P.Size, Flat = P.bLanded ? 0.3f : 0.35f + 0.35f * fabsf(cosf(P.Turn * 1.7f));
            Draw->AddQuadFilled(At(P.X - C + N * Flat, P.Y - N * Flat - C * Flat), At(P.X + C + N * Flat, P.Y + N * Flat - C * Flat), At(P.X + C - N * Flat, P.Y + N * Flat + C * Flat),
                                At(P.X - C - N * Flat, P.Y - N * Flat + C * Flat), Ink(P.Color));
        }
    }

    static bool Area(const char* Id, float X1, float Y1, float X2, float Y2, bool& bOver)
    {
        ImGui::SetCursorScreenPos(At(X1, Y1));
        const bool bPressed = ImGui::InvisibleButton(Id, At(X2 - X1, Y2 - Y1));
        bOver = ImGui::IsItemHovered();
        if (bOver)
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        return bPressed;
    }

    static void Box(float X1, float Y1, float X2, float Y2, ImU32 Color, float Round)
    {
        ImGui::GetWindowDrawList()->AddRectFilled(At(X1, Y1), At(X2, Y2), Ink(Color), Round * S);
    }

    static bool TabBar(const std::vector<std::string>& Names, int& Chosen, float X2, float Y1, float Y2)
    {
        bool bTouched = false;
        const float Size = 19.f, Gap = 30.f;
        std::vector<float> Wides;
        float X = X2 + Gap;
        for (auto& Name : Names)
        {
            Wides.push_back(Letters(Strong, Size * S, Name.c_str(), Name.c_str() + Name.size()) / S);
            X -= Wides.back() + Gap;
        }
        const float First = X;
        float From = 0.f, To = 0.f;
        for (int i = 0; i < (int)Names.size(); i++)
        {
            const std::string Id = "##tab" + std::to_string(i);
            const float W = Wides[(size_t)i];
            bool bOver = false;
            if (Area(Id.c_str(), X - Gap * 0.5f, Y1, X + W + Gap * 0.5f, Y2, bOver) && Chosen != i)
            {
                Chosen = i;
                bTouched = true;
            }
            if (Chosen == i)
            {
                From = X - First;
                To = From + W;
            }
            Text(Strong, Size, X, Y1, X + W + 8, Y2, -1, Mix(Grey, White, Spring(Id + "o", Chosen == i ? 1.f : bOver ? 0.6f : 0.f, 700.f)), Names[(size_t)i]);
            X += W + Gap;
        }
        const FSpan Under = Slide("##tabs", From, To);
        Box(First + Under.From, Y2 - 5, First + Under.To, Y2 - 2, White, 1.5f);
        return bTouched;
    }

    static bool Segments(const char* Key, const std::vector<std::string>& Names, int& Chosen, float X1, float Y1, float X2, float Y2, float Size)
    {
        bool bTouched = false;
        const float Each = (X2 - X1 - 8.f) / (float)Names.size();
        Box(X1, Y1, X2, Y2, Dark, 11);
        for (int i = 0; i < (int)Names.size(); i++)
        {
            const float X = X1 + 4.f + Each * (float)i;
            bool bOver = false;
            const std::string Id = std::string("##") + Key + std::to_string(i);
            if (Area(Id.c_str(), X, Y1, X + Each, Y2, bOver))
            {
                Chosen = i;
                bTouched = true;
            }
            Text(Strong, Size, X + 5, Y1, X + Each - 5, Y2, 0, Mix(Grey, White, Spring(Id + "over", bOver ? 1.f : 0.f, 900.f)), Names[(size_t)i]);
        }
        if (Chosen < 0)
            return bTouched;
        const float Goal = X1 + 4.f + Each * (float)Chosen;
        const FSpan Thumb = Slide(std::string("##") + Key, Goal - X1, Goal + Each - X1);
        const float A = X1 + (std::max)(Thumb.From, 3.f), B = X1 + (std::min)(Thumb.To, X2 - X1 - 3.f);
        if (B - A < 4.f)
            return bTouched;
        auto Draw = ImGui::GetWindowDrawList();
        Draw->PushClipRect(At(A, Y1), At(B, Y2), true);
        Box(A, Y1 + 4, B, Y2 - 4, White, 8);
        for (int i = 0; i < (int)Names.size(); i++)
        {
            const float X = X1 + 4.f + Each * (float)i;
            Text(Strong, Size, X + 5, Y1, X + Each - 5, Y2, 0, Black, Names[(size_t)i]);
        }
        Draw->PopClipRect();
        return bTouched;
    }

    static bool Check(FSetting& Each, float Y1, float Y2)
    {
        const float X2 = Wide - Side, Mid = (Y1 + Y2) * 0.5f, Half = 17.f, X = X2 - Half;
        bool bOver = false;
        const std::string Id = std::string("##") + Each.Key;
        const bool bPressed = Area(Id.c_str(), Side, Y1 + 3, X2, Y2 - 3, bOver), bHeld = ImGui::IsItemActive();
        if (bPressed)
            Each.Now = Each.Now > 0.f ? 0.f : 1.f;
        const bool bOn = Each.Now > 0.f;
        const float Full = std::clamp(Spring(Id + "on", bOn ? 1.f : 0.f, 620.f), 0.f, 1.f), Drawn = std::clamp(Spring(Id + "tick", bOn ? 1.f : 0.f, bOn ? 170.f : 1500.f), 0.f, 1.f);
        const float R = Half * (1.f - 0.10f * Spring(Id + "p", bHeld ? 1.f : 0.f, 900.f, 0.42f));
        auto Draw = ImGui::GetWindowDrawList();
        Draw->AddRect(At(X - R + 1, Mid - R + 1), At(X + R - 1, Mid + R - 1), Ink(Mix(IM_COL32(84, 84, 90, 255), White, Spring(Id + "o", bOver ? 0.7f : 0.f, 900.f))), 8.f * S, 0, 2.f * S);
        if (Full > 0.01f)
            Box(X - R * Full, Mid - R * Full, X + R * Full, Mid + R * Full, Accent, 9.f * Full);
        Tick(X, Mid, 17.f, Drawn, White, 3.f);
        return bPressed;
    }

    static bool Square(const char* Id, float X, float Y, float R, float Curve)
    {
        bool bOver = false;
        const bool bPressed = Area(Id, X - R, Y - R, X + R, Y + R, bOver);
        const float Real = R * (1.f - 0.10f * Spring(std::string(Id) + "p", ImGui::IsItemActive() ? 1.f : 0.f, 900.f, 0.42f));
        Box(X - Real, Y - Real, X + Real, Y + Real, Mix(Dark, DarkOver, Spring(std::string(Id) + "o", bOver ? 1.f : 0.f, 900.f)), Curve);
        return bPressed;
    }

    static std::string MostPlayers()
    {
        const std::string Most = std::to_string(MatchSettings::MaxPlayers());
        return Most + (MatchSettings::MaxPlayers() == FInfinite::MaxPlayers ? (" players at most in Infinite LateGame")
                                                                            : (" players at most"));
    }

    static bool Slider(FSetting& Each, float X1, float X2, float Mid)
    {
        bool bTouched = false, bOver = false;
        const bool bPlayers = !strcmp(Each.Key, "players");
        const float Max = bPlayers ? (std::min)(Each.Max, (float)MatchSettings::MaxPlayers()) : Each.Max;
        const float Before = (std::min)(Each.Now, Max);
        auto Draw = ImGui::GetWindowDrawList();
        const std::string Id = std::string("##") + Each.Key;
        const float Less = X1 + 18.f, More = X2 - 92.f;
        for (int Sign : { -1, 1 })
        {
            const float X = Sign < 0 ? Less : More;
            const bool bEnd = Before + Each.Step * (float)Sign < Each.Min || Before + Each.Step * (float)Sign > Max;
            if (Square((Id + (Sign < 0 ? "-" : "+")).c_str(), X, Mid, 18.f, 10.f))
            {
                Each.Now = std::clamp(Before + Each.Step * (float)Sign, Each.Min, Max);
                bTouched = true;
                if (bEnd)
                {
                    Shakes[Id] = 0.f;
                    if (Sign > 0 && bPlayers)
                        Toast(MostPlayers());
                }
            }
            const ImU32 Color = Ink(bEnd ? IM_COL32(110, 110, 116, 255) : White);
            Draw->AddRectFilled(At(X - 6.f, Mid - 1.2f), At(X + 6.f, Mid + 1.2f), Color);
            if (Sign > 0)
                Draw->AddRectFilled(At(X - 1.2f, Mid - 6.f), At(X + 1.2f, Mid + 6.f), Color);
        }
        const float From = Less + 32.f, To = More - 32.f;
        Area(Id.c_str(), From - 6, Mid - 20, To + 6, Mid + 20, bOver);
        const bool bHeld = ImGui::IsItemActive();
        if (bHeld && ImGui::IsMousePosValid())
        {
            const float Share = std::clamp((ImGui::GetIO().MousePos.x / S - From) / (To - From), 0.f, 1.f);
            Each.Now = std::clamp(roundf((Each.Min + Share * (Max - Each.Min)) / Each.Step) * Each.Step, Each.Min, Max);
            bTouched = true;
        }
        const float Value = (std::min)(Each.Now, Max);
        const float H = 4.f + 5.f * Spring(Id + "grow", bHeld ? 1.f : bOver ? 0.45f : 0.f, 520.f, 0.7f);
        const float X = From + (To - From) * std::clamp(Spring(Id + "x", (Value - Each.Min) / (Max - Each.Min), bHeld ? 2600.f : 420.f), 0.f, 1.f);
        Box(From, Mid - H, To, Mid + H, Dark, 4);
        Draw->PushClipRect(At(From - 1, Mid - H), At(X, Mid + H), true);
        Box(From, Mid - H, To, Mid + H, White, 4);
        Draw->PopClipRect();
        const float Big = Spring(Id + "big", bHeld ? 1.f : 0.f, 480.f, 0.62f), Off = Shake(Id);
        Number(Id, 25.f + 8.f * Big, Mid - 24, X2 + Off, Mid + 24, White, (int)Value);
        return bTouched;
    }

    static bool Row(FSetting& Each, float Y, float Tall, bool bLast)
    {
        const float Mid = Y + Tall * 0.5f, X2 = Wide - Side;
        const char* Hint = Each.Hint;
        for (auto& Choice : Each.Choices)
            if (Choice.About && fabsf(Choice.Value - Each.Now) < 0.01f)
                Hint = Choice.About;
        const bool bSwitch = Each.Choices.size() == 2 && Each.Choices[0].Value == 0.f && !strcmp(Each.Choices[0].Text, "Off");
        bool bTouched = bSwitch && Check(Each, Y, Y + Tall);
        const float Up = *Hint ? 12.f : 0.f;
        Text(Strong, 20, Side, Mid - 14 - Up, 420, Mid + 14 - Up, -1, White, Each.Title);
        if (*Hint)
            Text(Plain, 15, Side, Mid + 1, 440, Mid + 23, -1, Grey, Hint);
        if (!bLast)
            ImGui::GetWindowDrawList()->AddRectFilled(At(Side, Y + Tall - 0.5f), At(X2, Y + Tall + 0.5f), Ink(Line));
        if (bSwitch)
            return bTouched;
        if (Each.Choices.empty())
            return Slider(Each, 470, X2, Mid);
        std::vector<std::string> Names;
        int Chosen = -1;
        for (size_t c = 0; c < Each.Choices.size(); c++)
        {
            auto& Choice = Each.Choices[c];
            Names.push_back(Choice.Text);
            if (fabsf(Choice.Value - Each.Now) < 0.01f)
                Chosen = (int)c;
        }
        bTouched = Segments(Each.Key, Names, Chosen, X2 - (Names.size() == 2 ? 260.f : Names.size() > 4 && !strcmp(Each.Key, "rules") ? 470.f : 372.f), Mid - 20, X2, Mid + 20, 16.f);
        if (bTouched)
            Each.Now = Each.Choices[(size_t)Chosen].Value;
        return bTouched;
    }

    static void Map(float X1, float Y1, float X2, float Y2, int Match)
    {
        const float CX = (X1 + X2) * 0.5f, CY = (Y1 + Y2) * 0.5f, W = X2 - X1, H = Y2 - Y1, Pi = 3.14159265f;
        const auto Mouse = ImGui::GetIO().MousePos;
        const float MX = Mouse.x / S - CX, MY = Mouse.y / S - CY;
        const bool bOver = ImGui::IsMousePosValid() && fabsf(MX) < W * 0.5f && fabsf(MY) < H * 0.5f && bMoves;
        const float LeanY = Spring("##leany", bOver ? MX / W * 0.44f : 0.f, 130.f, 0.62f), LeanX = Spring("##leanx", bOver ? -MY / H * 0.36f : 0.f, 130.f, 0.62f);
        const float Lift = Spring("##lift", bOver ? 1.f : 0.f, 160.f, 0.7f), Shine = Spring("##shine", bOver ? 1.f : 0.f, 200.f);
        const float SX = Spring("##shinex", bOver ? MX : 0.f, 380.f), SY = Spring("##shiney", bOver ? MY : 0.f, 380.f);
        const float CosY = cosf(LeanY), SinY = sinf(LeanY), CosX = cosf(LeanX), SinX = sinf(LeanX), Size = 1.f + 0.02f * Lift;
        auto Put = [&](float X, float Y)
        {
            const float A = X * CosY, Z1 = X * SinY, B = Y * CosX - Z1 * SinX, Z = Y * SinX + Z1 * CosX, K = 860.f / (860.f + Z) * Size;
            return At(CX + A * K, CY + B * K);
        };
        auto Draw = ImGui::GetWindowDrawList();
        std::vector<ImVec2> P;

        const float Curve = 14.f;
        for (int Corner = 0; Corner < 4; Corner++)
            for (int i = 0; i <= 8; i++)
            {
                const float A = Pi * (0.5f * (float)Corner + 0.0625f * (float)i), OX = (Corner == 0 || Corner == 3 ? 1.f : -1.f), OY = Corner < 2 ? 1.f : -1.f;
                P.push_back(Put(OX * (W * 0.5f - Curve) + cosf(A) * Curve, OY * (H * 0.5f - Curve) + sinf(A) * Curve));
            }
        Draw->AddConvexPolyFilled(P.data(), (int)P.size(), Ink(IM_COL32(25, 27, 31, 255)));

        auto Shore = [&](float A)
        {
            const float R = H * 0.415f * (1.f + 0.07f * sinf(2 * A + 0.6f) + 0.055f * sinf(3 * A + 2.f) + 0.04f * sinf(5 * A + 1.1f) + 0.025f * sinf(9 * A + 0.3f) + 0.016f * sinf(16 * A) + 0.010f * sinf(29 * A + 2.f));
            return ImVec2(cosf(A) * R * 1.24f, sinf(A) * R);
        };
        const int Around = 150;
        P.clear();
        for (int i = 0; i < Around; i++)
        {
            const ImVec2 Each = Shore(2.f * Pi * (float)i / (float)Around);
            P.push_back(Put(Each.x, Each.y));
        }
        const ImU32 Land = Ink(IM_COL32(66, 70, 76, 255)), Water = Ink(IM_COL32(25, 27, 31, 255));
        const auto Flags = Draw->Flags;
        const ImVec2 Heart = Put(0, 0);
        Draw->Flags &= ~ImDrawListFlags_AntiAliasedFill;
        for (int i = 0; i < Around; i++)
            Draw->AddTriangleFilled(Heart, P[(size_t)i], P[(size_t)((i + 1) % Around)], Land);
        Draw->Flags = Flags;
        Draw->AddPolyline(P.data(), Around, Land, ImDrawFlags_Closed, 1.5f * S);
        auto Path = [&](std::initializer_list<ImVec2> Points, ImU32 Color, float Thick)
        {
            const std::vector<ImVec2> K(Points);
            P.clear();
            for (size_t i = 0; i + 1 < K.size(); i++)
                for (int j = 0; j < 10; j++)
                {
                    const ImVec2 A = K[i ? i - 1 : 0], B = K[i], C = K[i + 1], D = K[(std::min)(i + 2, K.size() - 1)];
                    const float T = (float)j / 10.f, T2 = T * T, T3 = T2 * T;
                    auto Mixed = [&](float a, float b, float c, float d) { return 0.5f * (2 * b + (c - a) * T + (2 * a - 5 * b + 4 * c - d) * T2 + (3 * b - a - 3 * c + d) * T3); };
                    P.push_back(Put(Mixed(A.x, B.x, C.x, D.x) * H, Mixed(A.y, B.y, C.y, D.y) * H));
                }
            P.push_back(Put(K.back().x * H, K.back().y * H));
            Draw->AddPolyline(P.data(), (int)P.size(), Color, 0, Thick * S);
        };
        Path({ { -0.16f, -0.46f }, { -0.12f, -0.27f }, { 0.03f, -0.16f }, { 0.05f, 0.02f }, { 0.20f, 0.12f }, { 0.22f, 0.27f }, { 0.34f, 0.46f } }, Water, 4.f);
        Path({ { 0.05f, 0.02f }, { -0.12f, 0.10f }, { -0.24f, 0.07f } }, Water, 3.f);
        P.clear();
        for (int i = 0; i < 28; i++)
        {
            const float A = 2.f * Pi * (float)i / 28.f, R = H * 0.062f * (1.f + 0.14f * sinf(2 * A + 1.f) + 0.08f * sinf(3 * A));
            P.push_back(Put(-0.27f * H + cosf(A) * R * 1.35f, 0.07f * H + sinf(A) * R));
        }
        Draw->AddConvexPolyFilled(P.data(), (int)P.size(), Water);

        static float Clock = 0.f;
        static int Last = -1;
        if (Last != Match)
        {
            Clock = 0.f;
            Last = Match;
        }
        Clock += bMoves ? Dt : 0.f;
        auto Soft = [](float T) { T = std::clamp(T, 0.f, 1.f); return T * T * (3.f - 2.f * T); };
        float ZX = 0.f, ZY = 0.f, R = 0.3f, Bus = -1.f;
        static const ImVec2 Stops[] = { { -0.30f, -0.16f }, { 0.10f, -0.26f }, { 0.34f, 0.02f }, { 0.08f, 0.10f }, { -0.06f, 0.29f }, { -0.38f, 0.16f } };
        const int Count = (int)std::size(Stops);
        if (Match == 0)
        {
            const float T = bMoves ? fmodf(Clock, 9.5f) : 4.f;
            Bus = T / 2.4f;
            const float Sizes[5] = { 0.465f, 0.32f, 0.21f, 0.11f, 0.03f }, Xs[5] = { 0.f, 0.07f, 0.16f, 0.11f, 0.15f }, Ys[5] = { 0.f, -0.04f, -0.08f, -0.14f, -0.12f };
            R = Sizes[0];
            for (int i = 0; i < 4; i++)
            {
                const float Share = Soft((T - 2.2f - 1.6f * (float)i) / 1.1f);
                R += (Sizes[i + 1] - Sizes[i]) * Share;
                ZX += (Xs[i + 1] - Xs[i]) * Share;
                ZY += (Ys[i + 1] - Ys[i]) * Share;
            }
        }
        else if (Match == 1)
        {
            const float T = bMoves ? fmodf(Clock, 5.f) : 0.f;
            const float First = Soft((T - 1.f) / 1.1f), Second = Soft((T - 2.8f) / 1.1f);
            ZX = -0.12f + 0.03f * First - 0.03f * Second;
            ZY = 0.20f - 0.03f * First;
            R = 0.15f - 0.06f * First - 0.06f * Second;
        }
        else
        {
            const float T = Clock / 2.6f;
            const int i = (int)T;
            const float Share = Soft((T - (float)i) * 1.15f);
            const ImVec2 A = Stops[i % Count], B = Stops[(i + 1) % Count];
            ZX = A.x + (B.x - A.x) * Share;
            ZY = A.y + (B.y - A.y) * Share;
            R = 0.115f;
            for (int j = 0; j < (std::min)(i + 1, Count); j++)
            {
                const ImVec2 C = Stops[(i - j + Count * 8) % Count], D = j ? Stops[(i - j + 1 + Count * 8) % Count] : ImVec2(ZX, ZY);
                const float Long = hypotf(D.x - C.x, D.y - C.y);
                for (float At1 = 0.f; At1 < Long; At1 += 0.034f)
                {
                    const float K1 = At1 / Long, K2 = (std::min)(1.f, (At1 + 0.018f) / Long);
                    const ImVec2 E(C.x + (D.x - C.x) * K1, C.y + (D.y - C.y) * K1), G(C.x + (D.x - C.x) * K2, C.y + (D.y - C.y) * K2);
                    if (hypotf(E.x - ZX, E.y - ZY) > R)
                        Draw->AddLine(Put(E.x * H, E.y * H), Put(G.x * H, G.y * H), Ink(IM_COL32(250, 250, 250, 200 - 34 * j)), 2.f * S);
                }
            }
        }
        const float Stiff = 190.f;
        ZX = Spring("##zonex", ZX, Stiff) * H;
        ZY = Spring("##zoney", ZY, Stiff) * H;
        R = Spring("##zoner", R, Stiff) * H;
        P.clear();
        for (int i = 0; i < 64; i++)
        {
            const float A = 2.f * Pi * (float)i / 64.f;
            P.push_back(Put(std::clamp(ZX + cosf(A) * R, -W * 0.5f + 4.f, W * 0.5f - 4.f), std::clamp(ZY + sinf(A) * R, -H * 0.5f + 4.f, H * 0.5f - 4.f)));
        }
        Draw->AddConvexPolyFilled(P.data(), 64, Ink(IM_COL32(250, 250, 250, 40)));
        Draw->AddPolyline(P.data(), 64, Ink(White), ImDrawFlags_Closed, 2.5f * S);
        if (Bus >= 0.f && Bus < 1.f)
        {
            const float AX = -0.70f, AY = 0.18f, BX = 0.70f, BY = -0.24f, X = AX + (BX - AX) * Bus, Y = AY + (BY - AY) * Bus;
            Draw->AddLine(Put(AX * H, AY * H), Put(X * H, Y * H), Ink(Accent), 3.f * S);
            Draw->AddCircleFilled(Put(X * H, Y * H), 6.f * S, Ink(Accent), 24);
        }

        if (Shine > 0.01f)
        {
            const int NX = 26, NY = 16;
            const ImVec2 UV = ImGui::GetFontTexUvWhitePixel();
            Draw->PrimReserve(NX * NY * 6, (NX + 1) * (NY + 1));
            const unsigned int First = Draw->_VtxCurrentIdx;
            for (int j = 0; j < NY; j++)
                for (int i = 0; i < NX; i++)
                {
                    const unsigned int V = First + (unsigned int)(j * (NX + 1) + i);
                    for (unsigned int K : { V, V + 1, V + NX + 2, V, V + NX + 2, V + NX + 1 })
                        Draw->PrimWriteIdx((ImDrawIdx)K);
                }
            for (int j = 0; j <= NY; j++)
                for (int i = 0; i <= NX; i++)
                {
                    const float X = W * ((float)i / NX - 0.5f), Y = H * ((float)j / NY - 0.5f), Far = hypotf(X - SX, Y - SY) / (H * 0.62f);
                    const bool bCorner = (i == 0 || i == NX) && (j == 0 || j == NY);
                    const float Light = bCorner ? 0.f : expf(-Far * Far * 2.6f) * Shine;
                    Draw->PrimWriteVtx(Put(X, Y), UV, Ink(IM_COL32(255, 255, 255, (int)(46.f * Light))));
                }
        }
    }

    static bool MatchList(FSetting& Match, float Top, float X2)
    {
        const std::string Seconds = std::to_string(FInfinite::RespawnSeconds), Zone = std::to_string(FInfinite::ZoneMinutes);
        const std::string About[3] = {
            "The whole match: you jump from the bus where you want, and the last one standing wins.",
            "Everybody drops into a small zone, already armed. The last one standing wins.",
            "Eliminated, you drop from the sky again " + Seconds + " seconds later with new weapons. The zone travels all over the map, and your friends join when they want.",
        };
        bool bTouched = false;
        const int Now = std::clamp((int)Match.Now, 0, 2);
        const float Before = Alpha, Soft = Blur;
        float Y = Top;
        for (int i = 0; i < 3; i++)
        {
            const std::string Id = "##match" + std::to_string(i);
            const float Open = std::clamp(Spring(Id + "open", i == Now ? 1.f : 0.f, 300.f), 0.f, 1.f), Tall = 45.f + 80.f * Open;
            bool bOver = false;
            if (Area(Id.c_str(), Side, Y, X2, Y + Tall, bOver) && i != Now)
            {
                const float Players = MatchSettings::Get("players");
                Match.Now = (float)i;
                if (MatchSettings::Get("players") < Players)
                    Toast(MostPlayers());
                bTouched = true;
            }
            const float Size = 29.f + 7.f * Spring(Id + "size", i == Now ? 1.f : 0.f, 420.f, 0.7f), Shown = Spring(Id + "o", i == Now ? 1.f : bOver ? 0.55f : 0.f, 700.f);
            Text(Strong, Size, Side - 1, Y, X2 + 20, Y + 44, -1, Mix(IM_COL32(120, 120, 126, 255), White, Shown), Match.Choices[(size_t)i].Text);
            const float Word = std::clamp((Open - 0.45f) / 0.55f, 0.f, 1.f);
            if (Word > 0.f)
            {
                Alpha = Before * Word;
                Blur = Soft + 5.f * (1.f - Word);
                Lines(Plain, 16, Side, Y + 47, X2, IM_COL32(186, 186, 192, 255), About[i]);
            }
            Alpha = Before;
            Blur = Soft;
            Y += Tall;
        }
        return bTouched;
    }

    bool Ask(int Seconds, bool bQuiet)
    {
        auto& Info = GameInfo();
        Accent = IM_COL32(Info.Accent[0], Info.Accent[1], Info.Accent[2], 255);
        Springs.clear();
        Swaps.clear();
        Numbers.clear();
        Shakes.clear();
        Papers.clear();
        ToastLeft = 0.f;
        BOOL bWanted = TRUE;
        SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &bWanted, 0);
        bMoves = bWanted != FALSE;

        const auto OldDpi = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        const HMONITOR Monitor = MonitorFromPoint(POINT{ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
        MONITORINFO Screen{ sizeof(Screen) };
        GetMonitorInfoW(Monitor, &Screen);
        const float RoomX = (float)(Screen.rcWork.right - Screen.rcWork.left), RoomY = (float)(Screen.rcWork.bottom - Screen.rcWork.top);
        S = (std::min)(ImGui_ImplWin32_GetDpiScaleForMonitor(Monitor), (std::min)((RoomX - 40.f) / Wide, (RoomY - 60.f) / High));

        WNDCLASSW Class{};
        Class.lpszClassName = L"GameserverSettings";
        Class.lpfnWndProc = Proc;
        Class.hInstance = GetModuleHandleW(nullptr);
        Class.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);
        RegisterClassW(&Class);
        const DWORD Style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        RECT Frame{ 0, 0, (LONG)(Wide * S), (LONG)(High * S) };
        AdjustWindowRect(&Frame, Style, FALSE);
        const int W = Frame.right - Frame.left, H = Frame.bottom - Frame.top;
        const std::string Title = MatchSettings::Title();
        HWND Window = CreateWindowExW(bQuiet ? WS_EX_NOACTIVATE : 0, Class.lpszClassName, std::wstring(Title.begin(), Title.end()).c_str(), Style, Screen.rcWork.left + ((int)RoomX - W) / 2,
                                      Screen.rcWork.top + ((int)RoomY - H) / 2, W, H, nullptr, nullptr, Class.hInstance, nullptr);

        if (HMODULE Dwm = Window ? LoadLibraryW(L"dwmapi.dll") : nullptr)
        {
            const BOOL bDark = TRUE;
            if (auto Set = (decltype(&DwmSetWindowAttribute))GetProcAddress(Dwm, "DwmSetWindowAttribute"))
            {
                Set(Window, 20, &bDark, sizeof(bDark));
                const COLORREF Bar = RGB(10, 10, 11);
                Set(Window, 35, &Bar, sizeof(Bar));
            }
        }

        IDXGISwapChain* Chain = nullptr;
        ID3D11Device* Device = nullptr;
        ID3D11DeviceContext* Context = nullptr;
        ID3D11RenderTargetView* Target = nullptr;
        if (Window)
        {
            DXGI_SWAP_CHAIN_DESC D{};
            D.BufferCount = 2;
            D.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            D.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            D.OutputWindow = Window;
            D.SampleDesc.Count = 1;
            D.Windowed = TRUE;
            const D3D_FEATURE_LEVEL Levels[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
            D3D_FEATURE_LEVEL Got{};
            for (auto Kind : { D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP })
                if (!Chain && FAILED(D3D11CreateDeviceAndSwapChain(nullptr, Kind, nullptr, 0, Levels, 2, D3D11_SDK_VERSION, &D, &Chain, &Device, &Got, &Context)))
                    Chain = nullptr;
            ID3D11Texture2D* Buffer = nullptr;
            if (Chain && SUCCEEDED(Chain->GetBuffer(0, IID_PPV_ARGS(&Buffer))) && Buffer)
            {
                Device->CreateRenderTargetView(Buffer, nullptr, &Target);
                Buffer->Release();
            }
        }

        const bool bReady = Target != nullptr;
        if (bReady)
        {
            ImGui::CreateContext();
            ImGui::GetIO().IniFilename = nullptr;
            Plain = Font("arial.ttf");
            Strong = Font("arialbd.ttf");
            if (!Plain)
                Plain = ImGui::GetIO().Fonts->AddFontDefault();
            if (!Strong)
                Strong = Plain;
            ImGui_ImplWin32_Init(Window);
            ImGui_ImplDX11_Init(Device, Context);

            bClosed = false;
            ShowWindow(Window, bQuiet ? SW_SHOWNOACTIVATE : SW_SHOWNORMAL);
            if (!bQuiet)
                SetForegroundWindow(Window);

            int Tab = 0, OldTab = -1;
            double Left = Seconds;
            bool bWait = false, bStart = false, bAgain = false;
            std::string Name = Info.Name;
            for (size_t i = 1; i < Name.size(); i++)
                Name[i] = (char)tolower((unsigned char)Name[i]);
            Name = Name.empty() ? std::string(Info.Version) : std::string(Info.Version) + " " + Name;
            float Age = 0.f, Hold = 0.f, Done = 0.f, Going = -1.f;
            LARGE_INTEGER Speed, Before;
            QueryPerformanceFrequency(&Speed);
            QueryPerformanceCounter(&Before);
            while (!bStart && !bClosed)
            {
                MSG M;
                while (PeekMessageW(&M, nullptr, 0, 0, PM_REMOVE))
                {
                    TranslateMessage(&M);
                    DispatchMessageW(&M);
                }
                LARGE_INTEGER Now;
                QueryPerformanceCounter(&Now);
                Dt = (float)((double)(Now.QuadPart - Before.QuadPart) / (double)Speed.QuadPart);
                Before = Now;
                if (!bWait && Going < 0.f)
                    Left -= Dt;
                if (Left <= 0.0 && Going < 0.f)
                    break;

                ImGui_ImplDX11_NewFrame();
                ImGui_ImplWin32_NewFrame();
                ImGui::NewFrame();
                ImGui::SetNextWindowPos(ImVec2(0, 0));
                ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
                ImGui::Begin("Settings", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
                ImGui::PopStyleVar();
                auto Draw = ImGui::GetWindowDrawList();
                bool bTouched = false;
                Alpha = 1.f;

                Blur = 0.f;

                Age += Dt;
                auto Appear = [&](float After)
                {
                    const float P = bMoves ? std::clamp((Age - After) / 0.38f, 0.f, 1.f) : 1.f, Late = powf(1.f - P, 3.f);
                    Alpha = 1.f - Late;
                    Blur = 7.f * Late;
                };
                Appear(0.05f);
                Text(Strong, 34, Side - 1, 24, 420, 66, -1, White, Name);
                Appear(0.13f);
                const std::vector<std::string> Tabs{ "Match", Info.bBosses ? "Bots and bosses" : "Bots", "Customs" };
                bTouched |= TabBar(Tabs, Tab, Wide - Side, 26, 68);

                static float FromSide = 0.f;
                if (Tab != OldTab)
                {
                    FromSide = OldTab < 0 ? 0.f : Tab > OldTab ? 1.f : -1.f;
                    if (OldTab >= 0)
                        Springs["##page"] = { 1.f, 0.f };
                    OldTab = Tab;
                }
                Appear(0.20f);
                const float Page = std::clamp(Spring("##page", 0.f, 520.f), 0.f, 1.f);
                Alpha *= 1.f - Page;
                Blur += 4.f * Page;
                float Y = 104.f + 10.f * Page, Tall = 66.f;
                if (Tab == 0)
                {
                    auto& Match = *MatchSettings::Find("match");
                    bTouched |= MatchList(Match, Y, 508);
                    Map(556, Y + 4, Wide - Side, Y + 232, std::clamp((int)Match.Now, 0, 2));
                    Y += 254.f;
                }
                size_t Rows = 0, Seen = 0;
                for (auto& Each : MatchSettings::All())
                    Rows += (int)Each.Tab == Tab && strcmp(Each.Key, "match");
                Tall = (std::min)(Tall, (High - 90.f - Y) / (float)(std::max)(Rows, (size_t)1));
                for (auto& Each : MatchSettings::All())
                    if ((int)Each.Tab == Tab && strcmp(Each.Key, "match"))
                    {
                        bTouched |= Row(Each, Y, Tall, ++Seen == Rows);
                        Y += Tall;
                    }
                Alpha = 1.f;
                Blur = 0.f;

                const float F = High - 82.f, G = F + 56.f, Mid = (F + G) * 0.5f;
                {
                    bool bOver = false;
                    Area("##usual", Side, F, Side + 214, G, bOver);
                    const bool bHeld = ImGui::IsItemActive();
                    bAgain = bAgain && bHeld;
                    Hold = std::clamp(Hold + (bHeld && !bAgain && Done <= 0.f ? Dt / 0.65f : -Dt * 5.f), 0.f, 1.f);
                    Done = (std::max)(0.f, Done - Dt);
                    if (Hold >= 1.f)
                    {
                        MatchSettings::Reset();
                        ToastLeft = 0.f;
                        Hold = 0.f;
                        bAgain = true;
                        Done = 1.6f;
                        Springs["##done"] = { 0.f, 0.f };
                        Springs["##usualp"] = { 1.f, -14.f };
                        bTouched = true;
                    }
                    const float Press = 2.5f * Spring("##usualp", bHeld ? 1.f : 0.f, 420.f, 0.35f);
                    const float X1 = Side + Press, X2 = Side + 214 - Press, Y1 = F + Press, Y2 = G - Press, Edge = X1 + (X2 - X1) * Hold;
                    const std::string Words = Done > 0.f ? "Done" : bHeld ? "Keep holding" : "Usual settings";
                    const float Ticked = Spring("##done", Done > 0.f ? 1.f : 0.f, Done > 0.f ? 130.f : 1500.f), Room = Done > 0.f ? 15.f : 0.f;
                    Box(X1, Y1, X2, Y2, Mix(Dark, DarkOver, Spring("##usualo", bOver ? 1.f : 0.f, 900.f)), 14);
                    Swap("usual", Strong, 17, X1 + 14 + Room, Y1, X2 - 14 + Room, Y2, 0, White, Words);
                    Tick(X1 + 52, Mid, 15, std::clamp(Ticked, 0.f, 1.f), White, 2.8f);
                    Draw->PushClipRect(At(X1, Y1), At(Edge, Y2), true);
                    Box(X1, Y1, X2, Y2, White, 14);
                    Swap("usual", Strong, 17, X1 + 14, Y1, X2 - 14, Y2, 0, Black, Words);
                    Draw->PopClipRect();
                }

                {
                    const float X = Side + 254.f;
                    if (Square("##wait", X, Mid, 28.f, 14.f))
                        bWait = !bWait;
                    const float P = std::clamp(Spring("##waiting", bWait ? 1.f : 0.f, 380.f), 0.f, 1.f);
                    for (int Which = 0; Which < 2; Which++)
                    {
                        const float Here = Which ? P : 1.f - P, K = 0.35f + 0.65f * Here, Soft = 5.f * (1.f - Here);
                        if (Here < 0.02f)
                            continue;
                        const int Copies = Soft < 0.2f ? 1 : 9;
                        for (int i = 0; i < Copies; i++)
                        {
                            const float OX = Copies == 1 ? 0.f : cosf(0.698f * (float)i) * Soft, OY = Copies == 1 ? 0.f : sinf(0.698f * (float)i) * Soft;
                            Alpha = Copies == 1 ? 1.f : Here * 0.24f;
                            if (Which)
                                Draw->AddTriangleFilled(At(X + OX - 6.f * K, Mid + OY - 10.f * K), At(X + OX + 11.f * K, Mid + OY), At(X + OX - 6.f * K, Mid + OY + 10.f * K), Ink(White));
                            else
                                for (float Side1 : { -1.f, 1.f })
                                    Box(X + OX + (Side1 * 5.f - 2.4f) * K, Mid + OY - 9.f * K, X + OX + (Side1 * 5.f + 2.4f) * K, Mid + OY + 9.f * K, White, 1.f);
                        }
                    }
                    Alpha = 1.f;
                }

                {
                    const float X1 = Side + 294, X2 = Wide - Side;
                    bool bOver = false;
                    const bool bPressed = Area("##start", X1, F, X2, G, bOver), bHeld = ImGui::IsItemActive();
                    if ((bPressed || ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) && Going < 0.f)
                    {
                        Going = 0.f;
                        Springs["##startp"] = { 1.f, -10.f };
                        if (bMoves)
                            Burst((X1 + X2) * 0.5f, F, X2 - X1);
                    }
                    const float Press = 3.f * Spring("##startp", bHeld ? 1.f : 0.f, 520.f, 0.35f), A = X1 + Press, B = X2 - Press, T = F + Press, U = G - Press;
                    const float Ran = 1.f - (float)std::clamp(Left / (std::max)(Seconds, 1), 0.0, 1.0);
                    if (Going >= 0.f)
                    {
                        Going += Dt;
                        if (Going > (bMoves ? 1.25f : 0.f))
                            bStart = true;
                    }
                    const float Fill = Spring("##fill", Going >= 0.f ? 1.f : Ran, Going >= 0.f ? 60.f : 220.f), Edge = A + (B - A) * std::clamp(Fill, 0.f, 1.f);
                    const std::string Words = Going >= 0.f ? "The server is starting" : "Start the server";
                    auto Put = [&](ImU32 Color)
                    {
                        Swap("start", Strong, 22, A + 26, T, B - 130, U, -1, Color, Words);
                        if (Going < 0.f && bWait)
                            Text(Strong, 22, B - 150, T, B - 24, U, 1, Color, "On hold");
                        else if (Going < 0.f)
                            Number("clock", 22, T, B - 24, U, Color, (int)ceil((std::max)(Left, 0.0)), "s");
                    };
                    Box(A, T, B, U, White, 14);
                    Put(Black);
                    Draw->PushClipRect(At(A, T), At(Edge, U), true);
                    Box(A, T, B, U, Accent, 14);
                    if (Going > 0.15f)
                        Sweep = (Going - 0.15f) / 0.75f;
                    Put(White);
                    Sweep = -1.f;
                    Draw->PopClipRect();
                    DrawPapers(X1, X2, F);
                }

                {
                    ToastLeft = (std::max)(0.f, ToastLeft - Dt);
                    const bool bHere = ToastLeft > 0.f;
                    const float P = std::clamp(Spring("##toast", bHere ? 1.f : 0.f, bHere ? 330.f : 1500.f, bHere ? 0.72f : 1.f), 0.f, 1.2f);
                    if (P > 0.01f)
                    {
                        const float W = Letters(Strong, 16.f * S, ToastText.c_str(), ToastText.c_str() + ToastText.size()) / S + 40.f, Top = F - 12.f - 42.f * P, CX = (Side + 294.f + Wide - Side) * 0.5f;
                        Alpha = (std::min)(1.f, P);
                        Draw->AddRectFilled(At(CX - W * 0.5f - 6, Top - 6), At(CX + W * 0.5f + 6, Top + 46), Ink(Back), 16.f * S);
                        Box(CX - W * 0.5f, Top, CX + W * 0.5f, Top + 40, White, 11);
                        Blur = 5.f * (1.f - (std::min)(1.f, P));
                        Text(Strong, 16, CX - W * 0.5f, Top, CX + W * 0.5f, Top + 40, 0, Black, ToastText);
                        Blur = 0.f;
                        Alpha = 1.f;
                    }
                }
                if (bTouched)
                    Left = (std::max)(Left, 20.0);

                ImGui::End();
                ImGui::Render();
                const ImVec4 Clear = ImGui::ColorConvertU32ToFloat4(Back);
                Context->OMSetRenderTargets(1, &Target, nullptr);
                Context->ClearRenderTargetView(Target, &Clear.x);
                ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
                Chain->Present(1, 0);
                Sleep(5);
            }
            ImGui_ImplDX11_Shutdown();
            ImGui_ImplWin32_Shutdown();
            ImGui::DestroyContext();
        }

        for (IUnknown* Each : { (IUnknown*)Target, (IUnknown*)Chain, (IUnknown*)Context, (IUnknown*)Device })
            if (Each)
                Each->Release();
        if (Window)
            DestroyWindow(Window);
        UnregisterClassW(Class.lpszClassName, Class.hInstance);
        SetThreadDpiAwarenessContext(OldDpi);
        return bReady;
    }
}
