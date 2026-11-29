#include "app.h"
#include "dialog_window.h"

#include "opengl.h"
#include "panels.h"
#include "pointer.h"
#include "shortcuts.h"
#include "style.h"

#include "fried/editor/editor_state.h"
#include "fried/editor/expression.h"
#include "fried/editor/version.h"

#include <backends/imgui_impl_opengl3.h>
#include <backends/imgui_impl_sdl2.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <set>

namespace editor_ui
{
    namespace
    {
        using fried::editor::Editor;

        std::string layoutFile()
        {
            std::filesystem::path directory = fried::editor::configDirectory();
            if (directory.empty())
            {
                directory = ".";
            }
            std::error_code ignored;
            std::filesystem::create_directories(directory, ignored);
            return (directory / "layout.ini").string();
        }

        constexpr int s_scalePercents[] = {75, 100, 125, 150, 175, 200, 250, 300};

        // Godot's: the hierarchy over the assets on the left, the scene and the game in the middle with the console and the issues underneath, and the inspector on the right.
        void buildGodotLayout(ImGuiID dockspace)
        {
            ImGuiID center = dockspace;
            ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.23f, nullptr, &center);
            ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.24f, nullptr, &center);
            ImGuiID leftBottom = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.42f, nullptr, &left);
            ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, nullptr, &center);
            ImGui::DockBuilderDockWindow("Hierarchy", left);
            ImGui::DockBuilderDockWindow("Assets", leftBottom);
            ImGui::DockBuilderDockWindow("Console###Console", bottom);
            ImGui::DockBuilderDockWindow("Issues###Issues", bottom);
            ImGui::DockBuilderDockWindow("Scene###Viewport", center);
            ImGui::DockBuilderDockWindow("Game###Game", center);
            ImGui::DockBuilderDockWindow("Inspector", right);
        }

        // Unity's default: the hierarchy on the left, the inspector on the right, the scene and the game in the middle, and the assets, console and issues underneath.
        void buildUnityLayout(ImGuiID dockspace)
        {
            ImGuiID center = dockspace;
            ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.20f, nullptr, &center);
            ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.26f, nullptr, &center);
            ImGuiID bottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.26f, nullptr, &center);
            ImGui::DockBuilderDockWindow("Hierarchy", left);
            ImGui::DockBuilderDockWindow("Inspector", right);
            ImGui::DockBuilderDockWindow("Issues###Issues", bottom);
            ImGui::DockBuilderDockWindow("Assets", bottom);
            ImGui::DockBuilderDockWindow("Console###Console", bottom);
            ImGui::DockBuilderDockWindow("Scene###Viewport", center);
            ImGui::DockBuilderDockWindow("Game###Game", center);
        }

        // Unity's 2 by 3: the hierarchy over the assets on the left, the scene over the game in the middle, and the inspector the full height on the right.
        void buildTwoByThreeLayout(ImGuiID dockspace)
        {
            ImGuiID center = dockspace;
            ImGuiID left = ImGui::DockBuilderSplitNode(center, ImGuiDir_Left, 0.22f, nullptr, &center);
            ImGuiID right = ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.26f, nullptr, &center);
            ImGuiID leftBottom = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.45f, nullptr, &left);
            ImGuiID centerBottom = ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.45f, nullptr, &center);
            ImGui::DockBuilderDockWindow("Hierarchy", left);
            ImGui::DockBuilderDockWindow("Assets", leftBottom);
            ImGui::DockBuilderDockWindow("Console###Console", leftBottom);
            ImGui::DockBuilderDockWindow("Issues###Issues", leftBottom);
            ImGui::DockBuilderDockWindow("Scene###Viewport", center);
            ImGui::DockBuilderDockWindow("Game###Game", centerBottom);
            ImGui::DockBuilderDockWindow("Inspector", right);
        }

        // The first time there is no saved layout, so the panels are put where the chosen layout has them.
        void buildLayout(ImGuiID dockspace, ImVec2 size, const std::string &layout)
        {
            ImGui::DockBuilderRemoveNode(dockspace);
            ImGui::DockBuilderAddNode(dockspace, ImGuiDockNodeFlags_DockSpace);
            ImGui::DockBuilderSetNodeSize(dockspace, size);
            if (layout == "2x3")
            {
                buildTwoByThreeLayout(dockspace);
            }
            else if (layout == "unity")
            {
                buildUnityLayout(dockspace);
            }
            else
            {
                buildGodotLayout(dockspace);
            }
            ImGui::DockBuilderFinish(dockspace);
        }

        void save(Editor &editor)
        {
            std::string error;
            if (!editor.save(&error))
            {
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Save", error.c_str(), nullptr);
            }
        }

        void saveAll(Editor &editor)
        {
            std::string error;
            if (!editor.saveAll(&error))
            {
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Save", error.c_str(), nullptr);
            }
        }

        // The keys that play, pause, step and stop, which are the editor's even while the game has the keyboard, as Godot's are.
        bool isPlayKey(int code)
        {
            return code == SDL_SCANCODE_F5 || code == SDL_SCANCODE_F6 || code == SDL_SCANCODE_F7 || code == SDL_SCANCODE_F8 || code == SDL_SCANCODE_F10;
        }

        // The panel that has the keyboard, by the id after "###" or by its whole name, so that a panel's keys act on what that panel shows.
        std::string focusedPanel()
        {
            ImGuiWindow *focused = ImGui::GetCurrentContext()->NavWindow;
            if (focused == nullptr)
            {
                return std::string();
            }
            std::string name = focused->RootWindow->Name;
            std::size_t hashes = name.find("###");
            return hashes == std::string::npos ? name : name.substr(hashes + 3);
        }

        void copyNode(Editor &editor)
        {
            std::string text = editor.copySelected();
            if (!text.empty())
            {
                ImGui::SetClipboardText(text.c_str());
            }
        }

        void pasteNode(Editor &editor)
        {
            const char *text = ImGui::GetClipboardText();
            editor.paste(text ? text : "");
        }

        bool sideBar(const char *name, ImGuiDir direction, float height, const std::function<void()> &content)
        {
            ImGuiWindowFlags flags = ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
            bool isOpen = ImGui::BeginViewportSideBar(name, ImGui::GetMainViewport(), direction, height, flags);
            if (isOpen)
            {
                content();
            }
            ImGui::End();
            return isOpen;
        }
    }

    float nextUiScale(float current, int step)
    {
        int count = (int)(sizeof(s_scalePercents) / sizeof(s_scalePercents[0]));
        int index = 0;
        for (int candidate = 0; candidate < count; ++candidate)
        {
            if (std::fabs(s_scalePercents[candidate] / 100.0f - current) < std::fabs(s_scalePercents[index] / 100.0f - current))
            {
                index = candidate;
            }
        }
        return s_scalePercents[std::clamp(index + step, 0, count - 1)] / 100.0f;
    }

    int run(Editor &editor)
    {
        bool isVideoReady = false;
#ifdef __linux__
        // A Wayland session runs the editor on Wayland, as XWayland cannot keep it at the screen's rate while the game's frames change every frame. Panels then stay inside the editor, since Wayland lets no program place its own windows; SDL_VIDEODRIVER=x11 brings back the windows of their own.
        if (std::getenv("SDL_VIDEODRIVER") == nullptr && std::getenv("WAYLAND_DISPLAY") != nullptr)
        {
            // The hint is named by its string, as the SDL of an older distribution has no constant for it.
            SDL_SetHint("SDL_VIDEODRIVER", "wayland");
            isVideoReady = SDL_Init(SDL_INIT_VIDEO) == 0;
            if (!isVideoReady)
            {
                SDL_ClearError();
                SDL_SetHint("SDL_VIDEODRIVER", nullptr);
            }
        }
#endif
        if (!isVideoReady && SDL_Init(SDL_INIT_VIDEO) != 0)
        {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Fried Editor", SDL_GetError(), nullptr);
            return 1;
        }
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

        fried::editor::EditorState::WindowPlacement normal{SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1500, 900, false};
        if (std::optional<fried::editor::EditorState::WindowPlacement> saved = fried::editor::EditorState::windowPlacement())
        {
            for (int display = 0; display < SDL_GetNumVideoDisplays(); ++display)
            {
                SDL_Rect bounds;
                SDL_Rect titleBar{saved->m_x, saved->m_y, saved->m_width, 32};
                if (SDL_GetDisplayBounds(display, &bounds) == 0 && SDL_HasIntersection(&bounds, &titleBar))
                {
                    normal = *saved;
                    break;
                }
            }
        }
        Uint32 windowFlags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (normal.m_isMaximized ? SDL_WINDOW_MAXIMIZED : 0);
        SDL_Window *window = SDL_CreateWindow(("Fried Editor " + fried::editor::version()).c_str(), normal.m_x, normal.m_y, normal.m_width, normal.m_height, windowFlags);
        if (!window)
        {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Fried Editor", SDL_GetError(), nullptr);
            SDL_Quit();
            return 1;
        }
        SDL_GLContext context = SDL_GL_CreateContext(window);
        SDL_GL_MakeCurrent(window, context);
        SDL_GL_SetSwapInterval(1);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiEvaluateNumberHook = [](const char *text, double *value) {
            std::optional<double> result = fried::editor::evaluateExpression(text);
            if (result)
            {
                *value = *result;
            }
            return result.has_value();
        };
        ImGuiIO &io = ImGui::GetIO();
        static const std::string s_layout = layoutFile();
        io.IniFilename = s_layout.c_str();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_ViewportsEnable;
        io.ConfigViewportsNoTaskBarIcon = true;
        // The windows that leave the editor have the system's title bar and border, as in Unity, so the window manager moves, resizes and closes them.
        io.ConfigViewportsNoDecoration = false;
        applyStyle();
        setUiScale(fried::editor::EditorState::uiScale());
        ImGui_ImplSDL2_InitForOpenGL(window, context);
        ImGui_ImplOpenGL3_Init("#version 330");

        Panels panels(editor);
        // Ctrl+P's `>` form runs these; each is what the menu item of the same name does.
        panels.setPaletteCommands({
            {"Save", nullptr, [&] { save(editor); }},
            {"Save All", [&] { return editor.hasModifiedScenes(); }, [&] { saveAll(editor); }},
            {"Play Project", [&] { return !editor.isPlaying() && !editor.isStartingPlay(); }, [&] { editor.startPlay(true); }},
            {"Play Current Scene", [&] { return !editor.isPlaying() && !editor.isStartingPlay(); }, [&] { editor.startPlay(false); }},
            {"Pause", [&] { return editor.isPlaying() && !editor.isPaused(); }, [&] { editor.setPaused(true); }},
            {"Resume", [&] { return editor.isPaused(); }, [&] { editor.setPaused(false); }},
            {"Next Frame", [&] { return editor.isPaused(); }, [&] { editor.stepFrame(); }},
            {"Stop", [&] { return editor.isPlaying() || editor.isStartingPlay(); }, [&] { editor.stopPlay(); }},
            {"Build and Run", [&] { return !editor.isPlaying() && editor.gameState() == fried::editor::GameRunner::State::Idle; }, [&] { editor.buildAndRun(); }},
            {"Rebuild Player", nullptr, [&] { editor.rebuildPlayer(); }},
            {"Undo", [&] { return editor.commands().canUndo(); }, [&] { editor.commands().undo(); }},
            {"Redo", [&] { return editor.commands().canRedo(); }, [&] { editor.commands().redo(); }},
        });
        Pointer pointer(window);
        bool isRunning = true;
        bool isCloseAsked = false;
        bool isSettingsOpen = false;
        bool isPlayerSettingsOpen = false;
        bool isLayoutBuilt = false;
        bool isLayoutResetAsked = false;
        std::string layout = fried::editor::EditorState::layout();
        bool isViewportShown = true;
        bool isGameShown = true;
        bool isHierarchyShown = true;
        bool isInspectorShown = true;
        bool isAssetsShown = true;
        bool isConsoleShown = true;
        bool isIssuesShown = true;
        bool isUndoHistoryShown = false;
        int startupFrame = 0;
        fried::editor::GameRunner::State previousGameState = editor.gameState();
        bool wasPlaying = false;
        std::string tabBeforePlay;
        bool hasLeftGame = false;
        int framesPlaying = 0;
        // The name of the window whose tab is on show in the group of tabs that holds the named window, or empty when it is not in one.
        auto foregroundTab = [](const char *name) -> std::string {
            ImGuiWindow *window = ImGui::FindWindowByName(name);
            if (!window || !window->DockNode || !window->DockNode->TabBar)
            {
                return std::string();
            }
            ImGuiID selected = window->DockNode->TabBar->SelectedTabId;
            for (ImGuiWindow *other : window->DockNode->Windows)
            {
                if (other->TabId == selected)
                {
                    return other->Name;
                }
            }
            return std::string();
        };
        std::set<int> heldGameKeys;
        std::set<Uint32> dialogsDone;

        while (isRunning)
        {
            SDL_Event event;
            while (SDL_PollEvent(&event))
            {
                ImGui_ImplSDL2_ProcessEvent(&event);
                pointer.handleEvent(event);
                if (event.type == SDL_KEYDOWN && !event.key.repeat)
                {
                    panels.noteKey((int)event.key.keysym.scancode);
                }
                if (editor.isPlaying() && panels.isGameFocused() && (event.type == SDL_KEYDOWN || event.type == SDL_KEYUP))
                {
                    // The game has the keyboard while its window has the focus. Escape takes it back, and Shift+Escape is the game's own Escape. The play keys (F5 to F8 and F10) stay the editor's.
                    int code = event.key.keysym.scancode;
                    bool isDown = event.type == SDL_KEYDOWN;
                    if (code == SDL_SCANCODE_ESCAPE && !(event.key.keysym.mod & KMOD_SHIFT))
                    {
                        if (isDown)
                        {
                            panels.releaseGame();
                        }
                    }
                    else if (!isPlayKey(code) && !event.key.repeat)
                    {
                        editor.gameSession().key(code, isDown);
                        if (isDown)
                        {
                            heldGameKeys.insert(code);
                        }
                        else
                        {
                            heldGameKeys.erase(code);
                        }
                    }
                }
                if (event.type == SDL_KEYDOWN && (event.key.keysym.mod & KMOD_CTRL))
                {
                    // By the character rather than the key, as "+" is a key of its own on some layouts.
                    SDL_Keycode key = event.key.keysym.sym;
                    int step = key == SDLK_PLUS || key == SDLK_EQUALS || key == SDLK_KP_PLUS ? 1 : key == SDLK_MINUS || key == SDLK_KP_MINUS ? -1 : 0;
                    if (step != 0)
                    {
                        float next = nextUiScale(uiScale(), step);
                        setUiScale(next);
                        fried::editor::EditorState::setUiScale(next);
                    }
                }
                if (event.type == SDL_DROPFILE)
                {
                    panels.fileDropped(event.drop.file);
                    SDL_free(event.drop.file);
                }
                // The windows of the panels have their own events, which are theirs to handle.
                bool isMainWindow = event.type != SDL_WINDOWEVENT || event.window.windowID == SDL_GetWindowID(window);
                // SDL sets a hint of its own when it shows a window, so the dialog hint is set again after it.
                if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_SHOWN)
                {
                    dialogsDone.erase(event.window.windowID);
                }
                if (event.type == SDL_WINDOWEVENT && isMainWindow && (event.window.event == SDL_WINDOWEVENT_MOVED || event.window.event == SDL_WINDOWEVENT_RESIZED)
                    && !(SDL_GetWindowFlags(window) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED)))
                {
                    SDL_GetWindowPosition(window, &normal.m_x, &normal.m_y);
                    SDL_GetWindowSize(window, &normal.m_width, &normal.m_height);
                }
                if (event.type == SDL_WINDOWEVENT && isMainWindow && event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)
                {
                    editor.refreshAssets();
                }
                if (event.type == SDL_QUIT || (event.type == SDL_WINDOWEVENT && isMainWindow && event.window.event == SDL_WINDOWEVENT_CLOSE))
                {
                    if (!editor.hasModifiedScenes())
                    {
                        isRunning = false;
                    }
                    else
                    {
                        isCloseAsked = true;
                    }
                }
            }

            editor.pump();
            fried::editor::GameRunner::State gameState = editor.gameState();
            if (previousGameState == fried::editor::GameRunner::State::Idle && gameState == fried::editor::GameRunner::State::Building)
            {
                ImGui::SetWindowFocus("Console###Console");
            }
            previousGameState = gameState;
            if (editor.isPlaying() && !wasPlaying)
            {
                // The game comes to the front, remembering the tab it covered so that Stop can put it back.
                std::string covered = foregroundTab("Game###Game");
                tabBeforePlay = covered == "Game###Game" ? std::string() : covered;
                hasLeftGame = false;
                framesPlaying = 0;
                ImGui::SetWindowFocus("Game###Game");
            }
            else if (editor.isPlaying() && ++framesPlaying > 3)
            {
                // Going to another panel while the game runs, which the toolbar's Stop does not count as, means Stop must not take that panel's place.
                ImGuiWindow *focused = ImGui::GetCurrentContext()->NavWindow;
                ImGuiWindow *root = focused ? focused->RootWindow : nullptr;
                if (root && root->DockNode && std::string(root->Name) != "Game###Game")
                {
                    hasLeftGame = true;
                }
            }
            else if (!editor.isPlaying() && wasPlaying)
            {
                // Only if the game is still the tab on show: whoever went to another tab meanwhile stays in it.
                if (!hasLeftGame && !tabBeforePlay.empty() && foregroundTab("Game###Game") == "Game###Game")
                {
                    ImGui::SetWindowFocus(tabBeforePlay.c_str());
                }
                tabBeforePlay.clear();
                panels.askPlayChanges();
            }
            if (!editor.isPlaying() || !panels.isGameFocused())
            {
                // A key that was down when the keyboard went back to the editor would stay down in the game.
                for (int code : heldGameKeys)
                {
                    if (editor.isPlaying())
                    {
                        editor.gameSession().key(code, false);
                    }
                }
                heldGameKeys.clear();
            }
            wasPlaying = editor.isPlaying();

            // The keyboard is the game's while it has the focus, so the arrows, Space and Tab must not move the interface's own selection.
            if (editor.isPlaying() && panels.isGameFocused())
            {
                io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
            }
            else
            {
                io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
            }

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();
            pointer.beginFrame();
            panels.setHeldMotion(pointer.takeHeldMotion());

            editor.setSnapHeld(io.KeyCtrl);
            // F5 plays the project from its start scene, F6 the open scene, F7 pauses, F8 stops and F10 lets one paused frame through, as in Godot. Not while a dialog or a menu is open.
            if (!io.WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId))
            {
                bool isGameRunning = editor.isPlaying() || editor.isStartingPlay();
                if (!isGameRunning && isShortcutPressed(Shortcut::PlayProject))
                {
                    editor.startPlay(true);
                }
                else if (!isGameRunning && isShortcutPressed(Shortcut::PlayScene))
                {
                    editor.startPlay(false);
                }
                else if (isGameRunning && isShortcutPressed(Shortcut::Stop))
                {
                    editor.stopPlay();
                }
                else if (editor.isPlaying() && isShortcutPressed(Shortcut::Pause))
                {
                    editor.setPaused(!editor.isPaused());
                }
                else if (isShortcutPressed(Shortcut::NextFrame))
                {
                    editor.stepFrame();
                }
            }
            // The keys are the game's while it has the focus.
            if (!io.WantTextInput && !editor.isModal() && !(editor.isPlaying() && panels.isGameFocused()))
            {
                // Delete, Duplicate, Copy and Paste act on nodes only from the panels that show them, as in Godot and Unity; the Assets panel has its own.
                std::string focus = focusedPanel();
                bool isNodeFocus = focus == "Hierarchy" || focus == "Viewport";
                // The tools and Frame give way to the free camera, which W, A, S, D, E and Q fly while the right button is held.
                bool isFlying = ImGui::IsMouseDown(ImGuiMouseButton_Right);
                if (isShortcutPressed(Shortcut::Undo))
                {
                    editor.commands().undo();
                }
                else if (isShortcutPressed(Shortcut::Redo) || isShortcutPressed(Shortcut::RedoAlternate))
                {
                    editor.commands().redo();
                }
                else if (isNodeFocus && isShortcutPressed(Shortcut::Duplicate))
                {
                    editor.duplicateSelected();
                }
                else if (isNodeFocus && isShortcutPressed(Shortcut::Copy))
                {
                    copyNode(editor);
                }
                else if (isNodeFocus && isShortcutPressed(Shortcut::Paste))
                {
                    pasteNode(editor);
                }
                else if (isShortcutPressed(Shortcut::QuickOpen))
                {
                    panels.showQuickOpen();
                }
                else if (isShortcutPressed(Shortcut::CreateNode))
                {
                    panels.showCreateNode(editor.selected());
                }
                else if (isShortcutPressed(Shortcut::NewScene))
                {
                    panels.showNewScene();
                }
                else if (isShortcutPressed(Shortcut::Save))
                {
                    save(editor);
                }
                else if (isShortcutPressed(Shortcut::SaveSceneAs))
                {
                    panels.showSaveSceneAs();
                }
                else if (isShortcutPressed(Shortcut::SaveAll))
                {
                    saveAll(editor);
                }
                else if (isShortcutPressed(Shortcut::Quit))
                {
                    isCloseAsked = editor.hasModifiedScenes();
                    isRunning = editor.hasModifiedScenes();
                }
                else if (isShortcutPressed(Shortcut::BuildAndRun))
                {
                    editor.buildAndRun();
                }
                else if (!isFlying && isShortcutPressed(Shortcut::MoveTool))
                {
                    editor.setGizmoMode(fried::editor::GizmoMode::Move);
                }
                else if (!isFlying && isShortcutPressed(Shortcut::RotateTool))
                {
                    editor.setGizmoMode(fried::editor::GizmoMode::Rotate);
                }
                else if (!isFlying && isShortcutPressed(Shortcut::ScaleTool))
                {
                    editor.setGizmoMode(fried::editor::GizmoMode::Scale);
                }
                else if (!isFlying && isShortcutPressed(Shortcut::FrameSelected))
                {
                    editor.focusSelected();
                }
                else if (isNodeFocus && isShortcutPressed(Shortcut::Delete))
                {
                    editor.removeSelected();
                }
            }

            if (ImGui::BeginMainMenuBar())
            {
                if (ImGui::BeginMenu("File"))
                {
                    if (ImGui::MenuItem("New Scene...", shortcutText(Shortcut::NewScene)))
                    {
                        panels.showNewScene();
                    }
                    if (ImGui::MenuItem("Save", shortcutText(Shortcut::Save)))
                    {
                        save(editor);
                    }
                    if (ImGui::MenuItem("Save Scene As...", shortcutText(Shortcut::SaveSceneAs), false, !editor.isPlaying()))
                    {
                        panels.showSaveSceneAs();
                    }
                    if (ImGui::MenuItem("Save All", shortcutText(Shortcut::SaveAll), false, editor.hasModifiedScenes()))
                    {
                        saveAll(editor);
                    }
                    if (ImGui::MenuItem("Quick Open...", shortcutText(Shortcut::QuickOpen)))
                    {
                        panels.showQuickOpen();
                    }
                    if (ImGui::BeginMenu("Open Scene"))
                    {
                        for (const std::string &path : editor.scenePaths())
                        {
                            std::string label = std::filesystem::path(path).filename().string();
                            if (ImGui::MenuItem(label.c_str(), nullptr, path == editor.scenePath()))
                            {
                                panels.openSceneFile(path);
                            }
                        }
                        ImGui::EndMenu();
                    }
                    if (ImGui::BeginMenu("Open Recent", !editor.recentScenes().empty()))
                    {
                        for (const std::string &path : editor.recentScenes())
                        {
                            std::string label = std::filesystem::path(path).filename().string();
                            if (ImGui::MenuItem(label.c_str(), nullptr, path == editor.scenePath()))
                            {
                                panels.openSceneFile(path);
                            }
                        }
                        ImGui::EndMenu();
                    }
                    bool isPlaying = editor.isPlaying() || editor.isStartingPlay();
                    if (ImGui::MenuItem("Play Project", shortcutText(Shortcut::PlayProject), false, !isPlaying))
                    {
                        editor.startPlay(true);
                    }
                    if (ImGui::MenuItem("Play Current Scene", shortcutText(Shortcut::PlayScene), false, !isPlaying))
                    {
                        editor.startPlay(false);
                    }
                    if (ImGui::MenuItem("Pause", shortcutText(Shortcut::Pause), editor.isPaused(), editor.isPlaying()))
                    {
                        editor.setPaused(!editor.isPaused());
                    }
                    if (ImGui::MenuItem("Next Frame", shortcutText(Shortcut::NextFrame), false, editor.isPaused()))
                    {
                        editor.stepFrame();
                    }
                    if (ImGui::MenuItem("Stop", shortcutText(Shortcut::Stop), false, isPlaying))
                    {
                        editor.stopPlay();
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Build and Run", shortcutText(Shortcut::BuildAndRun), false, !isPlaying && editor.gameState() == fried::editor::GameRunner::State::Idle))
                    {
                        editor.buildAndRun();
                    }
                    if (ImGui::MenuItem("Stop Built Game", nullptr, false, editor.gameState() != fried::editor::GameRunner::State::Idle))
                    {
                        editor.stopGame();
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Rebuild Player"))
                    {
                        editor.rebuildPlayer();
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Player Settings...", nullptr, isPlayerSettingsOpen))
                    {
                        isPlayerSettingsOpen = !isPlayerSettingsOpen;
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Quit", shortcutText(Shortcut::Quit)))
                    {
                        isCloseAsked = editor.hasModifiedScenes();
                        isRunning = editor.hasModifiedScenes();
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("Edit"))
                {
                    auto &commands = editor.commands();
                    std::string undo = "Undo " + commands.undoLabel();
                    std::string redo = "Redo " + commands.redoLabel();
                    if (ImGui::MenuItem(undo.c_str(), shortcutText(Shortcut::Undo), false, commands.canUndo()))
                    {
                        commands.undo();
                    }
                    if (ImGui::MenuItem(redo.c_str(), shortcutText(Shortcut::Redo), false, commands.canRedo()))
                    {
                        commands.redo();
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Duplicate", shortcutText(Shortcut::Duplicate), false, editor.selected().has_value()))
                    {
                        editor.duplicateSelected();
                    }
                    if (ImGui::MenuItem("Copy", shortcutText(Shortcut::Copy), false, editor.selected().has_value()))
                    {
                        copyNode(editor);
                    }
                    if (ImGui::MenuItem("Paste", shortcutText(Shortcut::Paste)))
                    {
                        pasteNode(editor);
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Project Settings...", nullptr, isSettingsOpen))
                    {
                        isSettingsOpen = !isSettingsOpen;
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("Window"))
                {
                    ImGui::MenuItem("Scene", nullptr, &isViewportShown);
                    ImGui::MenuItem("Game", nullptr, &isGameShown);
                    ImGui::MenuItem("Hierarchy", nullptr, &isHierarchyShown);
                    ImGui::MenuItem("Inspector", nullptr, &isInspectorShown);
                    ImGui::MenuItem("Assets", nullptr, &isAssetsShown);
                    ImGui::MenuItem("Console", nullptr, &isConsoleShown);
                    ImGui::MenuItem("Issues", nullptr, &isIssuesShown);
                    ImGui::MenuItem("Undo History", nullptr, &isUndoHistoryShown);
                    ImGui::Separator();
                    if (ImGui::BeginMenu("Layout"))
                    {
                        auto choose = [&](const char *label, const char *key) {
                            if (ImGui::MenuItem(label, nullptr, layout == key))
                            {
                                layout = key;
                                fried::editor::EditorState::setLayout(layout);
                                isLayoutResetAsked = true;
                            }
                        };
                        choose("Godot Default", "godot");
                        choose("Unity Default", "unity");
                        choose("Unity 2 by 3", "2x3");
                        ImGui::EndMenu();
                    }
                    if (ImGui::MenuItem("Reset Layout"))
                    {
                        isLayoutResetAsked = true;
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("View"))
                {
                    if (ImGui::BeginMenu("Interface Scale"))
                    {
                        for (int percent : s_scalePercents)
                        {
                            float scale = percent / 100.0f;
                            std::string label = std::to_string(percent) + "%";
                            if (ImGui::MenuItem(label.c_str(), nullptr, std::fabs(uiScale() - scale) < 0.001f))
                            {
                                setUiScale(scale);
                                fried::editor::EditorState::setUiScale(scale);
                            }
                        }
                        ImGui::EndMenu();
                    }
                    ImGui::EndMenu();
                }
                ImGui::SameLine(ImGui::GetWindowWidth() - scaled(260));
                ImGui::TextDisabled("%s%s", editor.project().name().c_str(), editor.hasModifiedScenes() ? "  *" : "");
                ImGui::EndMainMenuBar();
            }

            float bar = ImGui::GetFrameHeight() + 10;
            sideBar("##toolbar", ImGuiDir_Up, bar, [&] { panels.toolbar(); });
            sideBar("##status", ImGuiDir_Down, bar - 6, [&] { panels.statusBar(); });

            ImGuiID dockspace = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());
            if (!isLayoutBuilt)
            {
                isLayoutBuilt = true;
                if (!ImGui::DockBuilderGetNode(dockspace) || ImGui::DockBuilderGetNode(dockspace)->IsLeafNode())
                {
                    if (!std::filesystem::exists(s_layout) || std::filesystem::file_size(s_layout) < 64)
                    {
                        buildLayout(dockspace, ImGui::GetMainViewport()->Size, layout);
                    }
                }
            }

            if (isLayoutResetAsked)
            {
                isLayoutResetAsked = false;
                isViewportShown = isGameShown = isHierarchyShown = isInspectorShown = isAssetsShown = isConsoleShown = isIssuesShown = true;
                buildLayout(dockspace, ImGui::GetMainViewport()->Size, layout);
            }

            // A panel is drawn while its window is open, which its tab's close button and the Window menu change.
            auto panel = [](const char *title, bool *isShown, const std::function<void()> &draw, ImGuiWindowFlags flags = 0) {
                if (!*isShown)
                {
                    return;
                }
                // The tab's own close button is enough, without the one that each group of tabs adds at its corner.
                static ImGuiWindowClass s_panelClass = [] {
                    ImGuiWindowClass windowClass;
                    windowClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_NoCloseButton | ImGuiDockNodeFlags_NoWindowMenuButton;
                    return windowClass;
                }();
                ImGui::SetNextWindowClass(&s_panelClass);
                if (ImGui::Begin(title, isShown, flags))
                {
                    draw();
                }
                ImGui::End();
            };
            panel("Scene###Viewport", &isViewportShown, [&] { panels.viewport(); });
            // A layout saved before the game had a window has no place for it, so it joins the scene.
            if (ImGuiWindow *scene = ImGui::FindWindowByName("Scene###Viewport"); scene && scene->DockId)
            {
                ImGui::SetNextWindowDockID(scene->DockId, ImGuiCond_FirstUseEver);
            }
            panel("Game###Game", &isGameShown, [&] { panels.gameView(); });
            // The game sends frames only while there is a window to show them in.
            bool isGameDrawn = panels.takeGameDrawn();
            bool isSceneDrawn = panels.takeSceneDrawn();
            if (editor.isPlaying())
            {
                editor.gameSession().setShowing(isGameDrawn);
            }
            // The one player draws either the scene or the game's preview, and the scene wins when both are on screen.
            editor.setSceneWatched(isSceneDrawn);
            editor.setGamePreview(isGameDrawn && !isSceneDrawn && !editor.isPlaying());
            // The hierarchy moves its own selection with the arrows, so the interface's navigation must not move a frame of its own, which drifts from the selection and ends up in the search field.
            panel("Hierarchy", &isHierarchyShown, [&] { panels.hierarchy(); }, ImGuiWindowFlags_NoNavInputs);
            panel("Inspector", &isInspectorShown, [&] { panels.inspector(); });
            panel("Assets", &isAssetsShown, [&] { panels.assets(); });
            // A layout saved before the console existed has no place for it, so it joins the assets.
            if (ImGuiWindow *assets = ImGui::FindWindowByName("Assets"); assets && assets->DockId)
            {
                ImGui::SetNextWindowDockID(assets->DockId, ImGuiCond_FirstUseEver);
            }
            std::string consoleTitle = panels.consoleErrorCount() > 0 ? "Console (" + std::to_string(panels.consoleErrorCount()) + ")###Console" : "Console###Console";
            panel(consoleTitle.c_str(), &isConsoleShown, [&] { panels.console(); });
            std::string issuesTitle = panels.issueCount() > 0 ? "Issues (" + std::to_string(panels.issueCount()) + ")###Issues" : "Issues###Issues";
            panel(issuesTitle.c_str(), &isIssuesShown, [&] { panels.issues(); });
            panel("Undo History", &isUndoHistoryShown, [&] { panels.undoHistory(); });

            // The editor opens on the assets, unless the project has problems on the platform being previewed, which are what to see first.
            if (startupFrame < 3)
            {
                if (startupFrame == 0)
                {
                    panels.refreshIssues();
                }
                else if (startupFrame == 2)
                {
                    ImGui::SetWindowFocus(panels.issueCount() > 0 ? "Issues###Issues" : "Assets");
                }
                ++startupFrame;
            }

            if (panels.takeInputMapRequest())
            {
                isSettingsOpen = true;
            }
            if (isSettingsOpen)
            {
                panels.projectSettings(&isSettingsOpen);
            }
            if (isPlayerSettingsOpen)
            {
                panels.playerSettings(&isPlayerSettingsOpen);
            }
            panels.buildWindow();
            panels.quickOpen();
            panels.sceneChangeDialog();
            panels.playChangesDialog();
            panels.newSceneDialog();
            panels.saveSceneAsDialog();
            panels.yamlMigrationDialog();
            panels.createNodeDialog();

            if (isCloseAsked)
            {
                ImGui::OpenPopup("Unsaved Changes");
                isCloseAsked = false;
            }
            if (ImGui::BeginPopupModal("Unsaved Changes", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::TextUnformatted("Save the scenes that have changes before closing?");
                ImGui::Spacing();
                if (ImGui::Button("Save"))
                {
                    saveAll(editor);
                    isRunning = !editor.hasModifiedScenes();
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Discard"))
                {
                    isRunning = false;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
                {
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }

            pointer.endFrame(panels.isPanning(), panels.takeValueDrag());
            ImGui::Render();
            int width = 0, height = 0;
            SDL_GL_GetDrawableSize(window, &width, &height);
            glViewport(0, 0, width, height);
            glClearColor(0.085f, 0.085f, 0.105f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable)
            {
                SDL_Window *current = SDL_GL_GetCurrentWindow();
                SDL_GLContext currentContext = SDL_GL_GetCurrentContext();
                ImGui::UpdatePlatformWindows();
                // The windows the editor itself opens, the ones of its own window class, are dialogs of the main one, so the window manager keeps them above it until they are closed, and only above it. Menus, tooltips and panels dragged out are left alone.
                ImGuiPlatformIO &platform = ImGui::GetPlatformIO();
                for (int index = 1; index < platform.Viewports.Size; ++index)
                {
                    if (!(platform.Viewports[index]->Flags & ImGuiViewportFlags_NoAutoMerge))
                    {
                        continue;
                    }
                    // The backend keeps the number of the window as the viewport's handle.
                    Uint32 id = (Uint32)(intptr_t)platform.Viewports[index]->PlatformHandle;
                    SDL_Window *handle = SDL_GetWindowFromID(id);
                    if (handle && !dialogsDone.count(id) && keepDialogOf(handle, window))
                    {
                        dialogsDone.insert(id);
                    }
                }
                ImGui::RenderPlatformWindowsDefault();
                SDL_GL_MakeCurrent(current, currentContext);
            }
            SDL_GL_SwapWindow(window);

            std::string title = editor.document().name() + (editor.commands().isClean() ? "" : "*") + " - " + editor.project().name() + " - Fried Editor";
            SDL_SetWindowTitle(window, title.c_str());
        }

        editor.saveView();
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL2_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DeleteContext(context);
        normal.m_isMaximized = (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0;
        fried::editor::EditorState::setWindowPlacement(normal);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 0;
    }
}
