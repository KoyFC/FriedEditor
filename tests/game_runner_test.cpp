#include "environment.h"
#include "machines.h"
#include "fried/editor/game_runner.h"

#include <doctest/doctest.h>

#include <filesystem>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <thread>

namespace fs = std::filesystem;
using fried::editor::GameRunner;

TEST_CASE("the game runner reads the target from the project's CMakeLists")
{
    fs::path directory = fs::temp_directory_path() / "fried-game-runner-test";
    fs::create_directories(directory);
    std::ofstream(directory / "CMakeLists.txt") << "project(x)\nfried_add_game( my_game )\n";

    CHECK(GameRunner::targetName(directory.string()) == "my_game");
    CHECK(GameRunner::executablePath(directory.string(), linuxMachine()) == directory.string() + "/build/my_game");
    CHECK(GameRunner::executablePath(directory.string(), windowsMachineWithVisualStudio()) == directory.string() + "/build/Debug/my_game.exe");

    std::string error;
    auto steps = GameRunner::steps(directory.string(), "", linuxMachine(), &error);
    REQUIRE(steps.size() == 3);
    CHECK(steps[0].m_arguments[0] == "haxe");
    CHECK(steps[2].m_workDirectory == directory.string());

    GameRunner runner;
    fs::remove(directory / "CMakeLists.txt");
    CHECK_FALSE(runner.start(directory.string(), "", linuxMachine(), &error));
    CHECK(runner.state() == GameRunner::State::Failed);
    fs::remove_all(directory);
}

TEST_CASE("the game runner builds and runs the sandbox")
{
    const char *engine = std::getenv("FRIED_ENGINE");
    if (!engine)
    {
        return;
    }
    setEnvironment("SDL_VIDEODRIVER", "dummy");
    setEnvironment("SDL_AUDIODRIVER", "dummy");
    setEnvironment("SDL_RENDER_DRIVER", "software");
    std::string sandbox = std::string(engine) + "/sandbox";
    GameRunner runner;
    std::string error;
    REQUIRE(runner.start(sandbox, (fs::temp_directory_path() / "fried-game-runner-test.log").string(), fried::editor::machineToolchains(), &error));
    for (int i = 0; i < 3000 && runner.state() == GameRunner::State::Building; ++i)
    {
        runner.pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    REQUIRE(runner.state() == GameRunner::State::Running);
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    CHECK(runner.pump() == GameRunner::State::Running);
    runner.stop();
    CHECK(runner.state() == GameRunner::State::Idle);
}

TEST_CASE("a player is stale when a source is newer than it, and a project with an editor.hxml has its own")
{
    fs::path root = fs::temp_directory_path() / "fried-stale-test";
    fs::remove_all(root);
    fs::create_directories(root / "engine" / "src");
    fs::create_directories(root / "engine" / "native");
    fs::create_directories(root / "engine" / "editor" / "player" / "build");
    fs::create_directories(root / "project" / "src");
    std::string engine = (root / "engine").string(), project = (root / "project").string();

    using fried::editor::hasProjectPlayer;
    using fried::editor::isPlayerStale;
    using fried::editor::playerExecutablePath;

    fried::core::Toolchains machine = linuxMachine();
    CHECK(isPlayerStale(engine, project, machine));

    std::ofstream(root / "engine" / "src" / "a.hx") << "x";
    std::ofstream(root / "engine" / "editor" / "player" / "build" / "fried_editor_player") << "x";
    auto built = fs::last_write_time(root / "engine" / "src" / "a.hx") + std::chrono::seconds(10);
    fs::last_write_time(root / "engine" / "editor" / "player" / "build" / "fried_editor_player", built);
    CHECK_FALSE(isPlayerStale(engine, project, machine));

    fs::last_write_time(root / "engine" / "src" / "a.hx", built + std::chrono::seconds(10));
    CHECK(isPlayerStale(engine, project, machine));

    CHECK_FALSE(hasProjectPlayer(project));
    std::ofstream(root / "project" / "editor.hxml") << "x";
    CHECK(hasProjectPlayer(project));
    CHECK(playerExecutablePath(engine, project, machine) == project + "/build/editor-player/fried_project_editor_player");
    CHECK(playerExecutablePath(engine, project, windowsMachineWithVisualStudio()) == project + "/build/editor-player/Release/fried_project_editor_player.exe");
    CHECK(playerExecutablePath(engine, "/no/editor-hxml", windowsMachineWithVisualStudio()) == engine + "/editor/player/build/Release/fried_editor_player.exe");
    CHECK(isPlayerStale(engine, project, machine));
    fs::remove_all(root);
}

TEST_CASE("generated output under a build folder does not make a player stale, and a configured tree is not configured again")
{
    fs::path root = fs::temp_directory_path() / "fried-stale-build-test";
    fs::remove_all(root);
    fs::create_directories(root / "engine" / "src");
    fs::create_directories(root / "engine" / "editor" / "project-player");
    fs::create_directories(root / "engine" / "editor" / "player" / "build" / "cpp");
    fs::create_directories(root / "project" / "src");
    fs::create_directories(root / "project" / "build" / "editor-player");
    std::string engine = (root / "engine").string(), project = (root / "project").string();
    std::ofstream(root / "project" / "editor.hxml") << "x";
    std::ofstream(root / "engine" / "src" / "a.hx") << "x";
    std::ofstream(root / "project" / "build" / "editor-player" / "fried_project_editor_player") << "x";
    auto built = fs::last_write_time(root / "engine" / "src" / "a.hx") + std::chrono::seconds(10);
    fs::last_write_time(root / "project" / "build" / "editor-player" / "fried_project_editor_player", built);

    std::ofstream(root / "engine" / "editor" / "player" / "build" / "cpp" / "Generated.cpp") << "x";
    fs::last_write_time(root / "engine" / "editor" / "player" / "build" / "cpp" / "Generated.cpp", built + std::chrono::seconds(20));
    fried::core::Toolchains machine = linuxMachine();
    CHECK_FALSE(fried::editor::isPlayerStale(engine, project, machine));

    std::string error;
    auto fresh = fried::editor::PlayerBuilder::projectSteps(engine, project, "log", machine, &error);
    REQUIRE(fresh.size() == 3);

    std::ofstream(root / "project" / "build" / "editor-player" / "CMakeCache.txt") << "x";
    std::ofstream(root / "project" / "build" / "editor-player" / "build.ninja") << "x";
    auto configured = fried::editor::PlayerBuilder::projectSteps(engine, project, "log", machine, &error);
    CHECK(configured.size() == 2);
    fs::remove_all(root);
}
