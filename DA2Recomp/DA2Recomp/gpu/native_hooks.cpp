// The native renderer's hooks in the game's Direct3D (XDroid360, only in a build with the renderer:
// XDROID360_NATIVE_RENDERER). The renderer draws from the GPU ring, and two things it can't read
// there come from the game thread (native-renderer/src/nfsmw_nativo_ganchos.h):
//   - which shader container each D3D shader object was made from (the microcode in the ring is
//     already patched by D3D, so it can't be looked up by content);
//   - which shaders each Draw* had bound, with its primitive type and count, so the ring can pair
//     the draw with its shaders.
// (DA2) Dragon Age II runs on the Eclipse engine like Dragon Age: Origins and builds its shaders
// through D3D's creation functions from the containers in packages/core/data/shaders.erf, so the
// hooks are DAORecomp's (gpu/native_hooks.cpp there) at DA2's addresses. Its XDK Direct3D
// (2.0.20315) was matched to DAO's instruction by instruction (scripts/match_dao.py in the
// workspace):
//   CreateVertexShader sub_8261E668, CreatePixelShader sub_8261E480 (1.00 each): r3 the container
//     on entry, the new object in r3 on return (0 on failure).
//   DrawVertices sub_826285A0 (dev, prim, start, count; 0.93), DrawIndexedVertices sub_826289B8
//     (dev, prim, base, start, count; 0.93), DrawVerticesUP sub_82627F78 (dev, prim, count, data,
//     stride; 0.94), DrawIndexedVerticesUP sub_82628500 (dev, prim, min index, vertices, count,
//     ...; 0.97).
//   The device keeps the bound vertex shader at +0x3248 and the pixel shader at +0x3244
//     (SetVertexShader sub_8261CB98 0.96, SetPixelShader sub_8261C990 0.95; DAO's +0x31A0 and
//     +0x319C).
#include "stdafx.h"

#ifdef XDROID360_NATIVE_RENDERER

#include "kernel/function.h"
#include "kernel/game_build.h"
#include "kernel/vfs.h"

#include "nfsmw_nativo_ganchos.h"

#include <chrono>
#include <cstring>
#include <fstream>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

// The game's D3D Clear wrapper, which BeginTileHook calls.
extern "C" PPC_FUNC(__imp__sub_82626B58);

// Draw calls seen by the hooks below; the scene diagnostic reads it per pass.
static uint32_t g_drawCount = 0;

namespace
{
    namespace nativo = nfsmw::nativo;

    constexpr uint32_t kBoundVertexShader = 0x3248;
    constexpr uint32_t kBoundPixelShader = 0x3244;
    constexpr uint32_t kMaxContainer = 0x10000; // the renderer's own limit

    // The device offsets, set once when the library loads (before the game makes a device).
    struct ConfigureDevice
    {
        ConfigureDevice() { nativo::ConfigurarDispositivoD3D(kBoundVertexShader, kBoundPixelShader); }
    } s_configureDevice;

    // A container the shader library doesn't have (a shader D3D or Scaleform builds while the game
    // runs, which isn't in shaders.erf). Each is written once to
    // userdata/runtime_shaders/{vs,ps}_<FNV-1a 64 of the container>.bin, for the next library build.
    std::mutex s_mutex;
    std::unordered_set<uint64_t> s_saved;

    void SaveUnknown(uint8_t* base, uint32_t container, bool vertex)
    {
        // A container: its magic, the virtual part's size, the physical part's (microcode) size,
        // then the two parts back to back.
        const uint32_t virtualSize = PPC_LOAD_U32(container + 4);
        const uint32_t physicalSize = PPC_LOAD_U32(container + 8);
        if ((PPC_LOAD_U32(container) & ~1u) != 0x102A1100u || virtualSize < 24 ||
            uint64_t(virtualSize) + physicalSize > kMaxContainer)
            return;
        const uint8_t* bytes = base + container;
        const size_t size = size_t(virtualSize) + physicalSize;
        uint64_t hash = 1469598103934665603ull;
        for (size_t i = 0; i < size; i++)
            hash = (hash ^ bytes[i]) * 1099511628211ull;
        std::lock_guard lock(s_mutex);
        if (!s_saved.insert(hash).second)
            return;
        const auto folder = da2::kernel::VfsUserRoot() / "runtime_shaders";
        std::error_code error;
        std::filesystem::create_directories(folder, error);
        const auto path = folder / fmt::format("{}_{:016x}.bin", vertex ? "vs" : "ps", hash);
        if (std::filesystem::exists(path, error))
            return;
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes), std::streamsize(size));
        LOGI("Native renderer: saved the unknown {} shader {}", vertex ? "vertex" : "pixel", path.filename().string());
    }

    template <bool kVertex>
    void CreateShaderHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        const uint32_t container = ctx.r3.u32;
        const auto* entry = nativo::ganchos_detalle::IdentificarCreacion(base, container, kVertex);
        if (!entry && container)
            SaveUnknown(base, container, kVertex);
        original(ctx, base);
        if (ctx.r3.u32 != 0)
            nativo::ganchos_detalle::RecordarCreacion(ctx.r3.u32, entry, kVertex);
    }

    // r3 the device; r4..r7 as the call has them (the renderer reads type and count from them).
    template <nativo::FuncionDibujo kFunction>
    void DrawHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        ++g_drawCount;
        nativo::AnotarDibujo(kFunction, base, ctx.r3.u32, ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32);
        original(ctx, base);
        // A record its FlushState didn't take goes to the queue.
        nativo::TerminarDibujo();
    }

    void CreateVertexShaderHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        CreateShaderHook<true>(ctx, base, original);
    }
    void CreatePixelShaderHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        CreateShaderHook<false>(ctx, base, original);
    }
    void DrawVerticesHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        DrawHook<nativo::FuncionDibujo::kVertices>(ctx, base, original);
    }
    void DrawIndexedVerticesHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        DrawHook<nativo::FuncionDibujo::kIndexados>(ctx, base, original);
    }
    void DrawVerticesUPHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        DrawHook<nativo::FuncionDibujo::kVerticesUP>(ctx, base, original);
    }
    void DrawIndexedVerticesUPHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        DrawHook<nativo::FuncionDibujo::kIndexadosUP>(ctx, base, original);
    }
}

namespace da2::gpu::native
{
    bool Active(); // android/runtime/native_host.cpp: the native renderer runs (not Xenia)
}

namespace
{
    // The engine's switch for its MSAA scene in predicated tiles: a byte in the data section (1 on
    // the disc, never written by the code), which sub_8241D570 copies to 82D13149, the flag the
    // per-tile pass setup (sub_824213D8, tile rectangles 1280x512 and 1280x208 at 82D13154) and
    // three other readers test. At 1280x720 the scene is drawn in two tiles, which the EDRAM-free
    // renderer doesn't put back together: the bottom strip came out mirrored on the phone. With it
    // 0 the scene is one tile (without the MSAA edges), as with Mass Effect's word. Only with the
    // native renderer: Xenia emulates the tiles.
    constexpr uint32_t kSceneTiling = 0x82D13148;
    constexpr uint32_t kSceneTilingCopy = 0x82D13149;

    void SceneTilingCopyHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        const bool native = da2::gpu::native::Active();
        if (native && PPC_LOAD_U8(kSceneTiling) != 0)
        {
            PPC_STORE_U8(kSceneTiling, 0);
            LOGI("Native renderer: the scene's MSAA tiling off");
        }
        original(ctx, base);
        if (native)
            PPC_STORE_U8(kSceneTilingCopy, 0);
    }
}

GAME_HOOK_ONE(sub_8241D570, SceneTilingCopyHook)

namespace
{
    // The scene's two tiles are two whole passes in the engine, whatever the byte above says: its
    // scene loop (sub_82565060) stores 1 to 82D13D94, calls BeginTile(0) (sub_824213D8, r4 the
    // tile), draws the scene (sub_825581A8), EndTile (sub_82421650), then stores 2 and does the
    // same for tile 1. Each pass draws what the visibility setup (sub_8254EEB8 ->
    // sub_82AB65E0(obj, 82D13DA0, 2)) gave its tile. With the tiling byte off, BeginTile is a D3D
    // Clear of depth and stencil only (flags 48) and two state calls (sub_82616DE8 and
    // sub_82616E18, dev, 2), the same for both tiles: the colour stays, but the second pass's depth
    // starts empty, so its sky covered everything the first pass had drawn. What was left was the
    // second tile's objects: no distant terrain, objects coming and going at the tile's edge; in
    // the Gallows courtyard, with other splits of the screen, the near floor or nearly everything
    // went. So with the native renderer BeginTile(1) is skipped: the second pass draws its
    // objects into the first pass's colour and depth, the sky stays behind both, and the frame has
    // every object of both tiles. Skipping the second pass instead, or turning the engine's tile
    // switch 82D13CEA off, left the frame without its scene resolves (red); giving the second
    // pass both tiles' mask bits (82D13D94 = 3) changed nothing, as whole groups are filtered
    // before the mask; splitting the screen differently for visibility works in some places only.
    //
    // Environment variables (tests; e.g. the launcher's env.txt; native renderer only):
    //   DA2_TILE_RECTS=<rows>  visibility tiles of the top <rows> rows (1..719) and the rest
    //   DA2_TILE_RECTS=full    both visibility tiles the whole screen (the game hung once the level
    //                          had loaded)
    //   DA2_KEEP_TILE1_CLEAR=1 BeginTile(1) runs as the game has it (the pre-da2-19 behaviour)
    //   DA2_NO_SCENE_CLEAR=1   the scene's colour isn't cleared at BeginTile(0) (before da2-25)
    //   DA2_SKIP_TILE0=1       the first pass's scene draw is skipped (its Begin and End stay)
    //   DA2_LOG_RESOLVES=1     each distinct caller of the D3D resolve (sub_8262A9B0), with its
    //                          arguments, destination and the tile state, once in da2.log; and
    //                          every resolve after a pause of its caller (da2-21 diagnostic)
    constexpr uint32_t kTileRects = 0x82D13DA0;     // D3DRECT {x1, y1, x2, y2}[2]
    constexpr uint32_t kTilePassActive = 0x82D4C07C; // byte: BeginTile's MSAA path sets it
    constexpr uint32_t kSceneTileMask = 0x82D13D94;
    constexpr uint32_t kSceneTilesSwitch = 0x82D13CEA;
    constexpr uint32_t kDevicePointer = 0x82D4C078; // the D3D device BeginTile uses

    bool EnvIs(const char* name, const char* value)
    {
        const char* text = getenv(name);
        return text && strcmp(text, value) == 0;
    }

    constexpr uint32_t kDefaultTileSplit = 0; // the game's own visibility tiles

    // Read at first use: the launcher applies env.txt after it loads this library.
    // 0: the game's own tiles; 720: both the whole screen; else the rows of tile 0.
    uint32_t TileSplit()
    {
        static const uint32_t s_rows = [] {
            const char* text = getenv("DA2_TILE_RECTS");
            if (!text || !*text || strcmp(text, "game") == 0)
                return kDefaultTileSplit;
            if (strcmp(text, "full") == 0)
                return 720u;
            const long rows = strtol(text, nullptr, 10);
            return rows >= 1 && rows <= 719 ? uint32_t(rows) : kDefaultTileSplit;
        }();
        return s_rows;
    }
    bool KeepSecondTileClear() { static const bool s_on = EnvIs("DA2_KEEP_TILE1_CLEAR", "1"); return s_on; }
    bool NoSceneClear() { static const bool s_on = EnvIs("DA2_NO_SCENE_CLEAR", "1"); return s_on; }
    bool SkipFirstTile() { static const bool s_on = EnvIs("DA2_SKIP_TILE0", "1"); return s_on; }
    bool LogResolves() { static const bool s_on = EnvIs("DA2_LOG_RESOLVES", "1"); return s_on; }
    uint32_t s_currentTile = 0; // render thread only

    void TileRectsHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        const uint32_t split = TileSplit();
        if (!split || ctx.r4.u32 != kTileRects || ctx.r5.u32 != 2 || !da2::gpu::native::Active())
        {
            original(ctx, base);
            return;
        }
        uint32_t saved[8];
        for (uint32_t i = 0; i < 8; i++)
            saved[i] = PPC_LOAD_U32(kTileRects + i * 4);
        // Tile 0: rows 0..split; tile 1: rows split..720 (or both 0..720 with "full").
        PPC_STORE_U32(kTileRects + 4, 0);
        PPC_STORE_U32(kTileRects + 12, split);
        PPC_STORE_U32(kTileRects + 16 + 4, split == 720 ? 0 : split);
        PPC_STORE_U32(kTileRects + 16 + 12, 720);
        static bool s_logged = false;
        if (!s_logged)
        {
            s_logged = true;
            LOGI("Native renderer: the scene's visibility tiles are rows 0-{} and {}-720", split, split == 720 ? 0 : split);
        }
        original(ctx, base);
        for (uint32_t i = 0; i < 8; i++)
            PPC_STORE_U32(kTileRects + i * 4, saved[i]);
    }

    // Scene diagnostic (da2-20): per call of the scene loop (sub_82565060), the tile switch
    // (82D13CEA), the passes drawn, whether BeginTile(1) was skipped, the visibility rects
    // (82D13DA0) and the draws of each pass. A line goes to da2.log whenever anything but the
    // draw counts changes, and at most every 10 s otherwise.
    struct SceneFrame
    {
        uint32_t passes = 0;
        uint32_t draws[3] = {};
        bool tile1Skipped = false;
        uint32_t beginTiles = 0;
    };
    SceneFrame s_frame; // render thread only
    uint64_t s_sceneLoops = 0;

    void BeginTileHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        const bool clearScene = ctx.r4.u32 == 0 && PPC_LOAD_U8(kSceneTilingCopy) == 0 && !NoSceneClear() &&
            da2::gpu::native::Active();
        s_currentTile = ctx.r4.u32;
        ++s_frame.beginTiles;
        // The second tile keeps the first one's depth (see above); only with the tiling byte off,
        // where BeginTile is just that clear and state.
        if (ctx.r4.u32 == 1 && PPC_LOAD_U8(kSceneTilingCopy) == 0 && !KeepSecondTileClear() &&
            da2::gpu::native::Active())
        {
            static bool s_logged = false;
            if (!s_logged)
            {
                s_logged = true;
                LOGI("Native renderer: the scene's second tile draws over the first (no depth clear)");
            }
            s_frame.tile1Skipped = true;
            return;
        }
        original(ctx, base);
        if (clearScene)
        {
            // With the tiling byte on, BeginTile clears the colour to opaque black (D3D Clear
            // sub_82626B58: no rectangles, flags 15 = the four targets, colour, z 1.0); with it off,
            // as we set it (above), only depth and stencil. Each frame then started from the last
            // finished one, and where no sky covers it the bloom added up to white: the character
            // creation's background. So the same clear, with the game's arguments. The tiled branch
            // also needs the render target object's byte +192, which the game sets around the world's
            // scene only (sub_82456530); in the menus' scenes it is 0, and they need the clear most.
            // What the call changes are volatile registers, free once BeginTile has returned.
            static bool s_logged = false;
            if (!s_logged)
            {
                s_logged = true;
                LOGI("Native renderer: the scene's colour is cleared to black, as in the tiled path");
            }
            ctx.r3.u64 = PPC_LOAD_U32(kDevicePointer);
            ctx.r4.u64 = 0;
            ctx.r5.u64 = 0;
            ctx.r6.u64 = 15;
            ctx.r7.u64 = 0xFF000000u;
            ctx.r9.u64 = 0;
            ctx.r10.u64 = 0;
            ctx.f1.f64 = 1.0;
            __imp__sub_82626B58(ctx, base);
        }
    }

    void SceneDrawHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        const uint32_t before = g_drawCount;
        struct Count
        {
            uint32_t before;
            ~Count()
            {
                const uint32_t pass = s_frame.passes < 3 ? s_frame.passes : 2;
                s_frame.draws[pass] += g_drawCount - before;
                ++s_frame.passes;
            }
        } count{before};
        if (SkipFirstTile() && s_currentTile == 0 && da2::gpu::native::Active())
        {
            static bool s_logged = false;
            if (!s_logged)
            {
                s_logged = true;
                LOGI("Native renderer test: the first tile's scene draw is skipped (DA2_SKIP_TILE0=1)");
            }
            return;
        }
        original(ctx, base);
    }

    // r3 the device, r4..r7 the resolve's arguments (r6 the destination texture, when there is one).
    void ResolveHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        if (LogResolves())
        {
            static std::unordered_set<uint64_t> s_seen;
            const uint32_t destination = ctx.r6.u32;
            uint32_t words[8] = {};
            if (destination >= 0x40000000u && destination < 0xC0000000u)
                for (uint32_t i = 0; i < 8; i++)
                    words[i] = PPC_LOAD_U32(destination + i * 4);
            const uint32_t state = (uint32_t(PPC_LOAD_U8(kTilePassActive)) << 24) | (PPC_LOAD_U32(kSceneTileMask) & 0xFF) << 16 |
                (uint32_t(PPC_LOAD_U8(kSceneTilesSwitch)) << 8) | s_currentTile;
            const uint64_t key = (uint64_t(uint32_t(ctx.lr)) << 32) ^ (uint64_t(words[6]) * 31) ^ (uint64_t(ctx.r4.u32) << 8) ^ state;
            // (da2-21 diagnostic) Besides each distinct call, log every call that follows a pause of
            // its caller (half a second or more without a resolve from it): the one-shot copies,
            // such as the frozen frame behind the loading and death screens (A07F3DD0), which the
            // key above shows only once. The destination's fetch constant (words 8..13) gives the
            // copy's address, to match it with the renderer's log.
            static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_lastCall;
            static uint32_t s_oneShots = 0;
            const auto now = std::chrono::steady_clock::now();
            std::lock_guard lock(s_mutex);
            auto& last = s_lastCall[uint32_t(ctx.lr)];
            const bool afterPause = last != std::chrono::steady_clock::time_point{} && now - last >= std::chrono::milliseconds(500);
            last = now;
            if (afterPause && s_oneShots < 4000)
            {
                s_oneShots++;
                uint32_t fetch[6] = {};
                if (destination >= 0x40000000u && destination < 0xC0000000u)
                    for (uint32_t i = 0; i < 6; i++)
                        fetch[i] = PPC_LOAD_U32(destination + 32 + i * 4);
                LOGI("Resolve again from {:08X}: dest {:08X} fetch {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} | r4 {:08X} tiles switch {} tile {}",
                    uint32_t(ctx.lr), destination, fetch[0], fetch[1], fetch[2], fetch[3], fetch[4], fetch[5],
                    ctx.r4.u32, PPC_LOAD_U8(kSceneTilesSwitch), s_currentTile);
            }
            if (s_seen.size() < 256 && s_seen.insert(key).second)
            {
                LOGI("Resolve from {:08X}: r4 {:08X} r5 {:08X} r6 {:08X} r7 {:08X} | dest {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} {:08X} | "
                     "tile pass {} mask {:08X} tiles switch {} msaa byte {} tile {}",
                    uint32_t(ctx.lr), ctx.r4.u32, ctx.r5.u32, destination, ctx.r7.u32,
                    words[0], words[1], words[2], words[3], words[4], words[5], words[6], words[7],
                    PPC_LOAD_U8(kTilePassActive), PPC_LOAD_U32(kSceneTileMask), PPC_LOAD_U8(kSceneTilesSwitch),
                    PPC_LOAD_U8(kSceneTilingCopy), s_currentTile);
            }
        }
        original(ctx, base);
    }
}

namespace
{
    void SceneLoopHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        s_frame = SceneFrame{};
        const uint32_t drawsBefore = g_drawCount;
        original(ctx, base);
        ++s_sceneLoops;

        uint32_t rects[8];
        for (int i = 0; i < 8; ++i)
            rects[i] = PPC_LOAD_U32(kTileRects + 4 * i);
        const uint32_t tileSwitch = PPC_LOAD_U8(kSceneTilesSwitch);
        const uint32_t tilingCopy = PPC_LOAD_U8(kSceneTilingCopy);

        static uint32_t s_lastKey[12] = {~0u};
        const uint32_t key[12] = {tileSwitch, tilingCopy, s_frame.passes, s_frame.beginTiles,
            uint32_t(s_frame.tile1Skipped), rects[0], rects[1], rects[2], rects[3], rects[4], rects[5],
            rects[6] ^ (rects[7] << 16)};
        static auto s_lastLog = std::chrono::steady_clock::time_point{};
        const auto now = std::chrono::steady_clock::now();
        const bool changed = memcmp(key, s_lastKey, sizeof(key)) != 0;
        if (!changed && now - s_lastLog < std::chrono::seconds(10))
            return;
        memcpy(s_lastKey, key, sizeof(key));
        s_lastLog = now;
        LOGI("Scene {} #{}: tile switch {} msaa copy {} | passes {} begin-tiles {} tile1 skipped {} | "
            "rects ({},{})-({},{}) ({},{})-({},{}) | draws pass0 {} pass1 {} more {} loop {}",
            changed ? "CHANGE" : "state", s_sceneLoops, tileSwitch, tilingCopy, s_frame.passes,
            s_frame.beginTiles, s_frame.tile1Skipped ? 1 : 0, rects[0], rects[1], rects[2], rects[3],
            rects[4], rects[5], rects[6], rects[7], s_frame.draws[0], s_frame.draws[1],
            s_frame.draws[2], g_drawCount - drawsBefore);
    }
}

namespace
{
    // Camera diagnostic (da2-24): what the visibility setup sub_8254EEB8 (r3 the scene view, r4 the
    // camera) culls with. The world vanished after a dialogue, depending on the view angle: the game
    // itself submitted 29 draws instead of 700. The function's locals are read from its stack frame
    // right after it returns (frame 672 bytes; nothing else has run on that stack yet), so the game
    // sees no extra call: +128 left/right/top/bottom, near, far (floats) and the off-center flag,
    // +160 direction, +192 up, +224 position. One line per camera and second in da2.log; "draws/frame"
    // is the average of all Draw* calls per scene loop since the last line of any camera.
    void VisibilitySetupHook(PPCContext& ctx, uint8_t* base, PPCFunc* original)
    {
        constexpr uint32_t kFrameSize = 672;
        const uint32_t view = ctx.r3.u32, camera = ctx.r4.u32, frame = ctx.r1.u32 - kFrameSize;
        original(ctx, base);

        static std::unordered_map<uint32_t, std::chrono::steady_clock::time_point> s_lastLog;
        static uint32_t s_lines = 0, s_lastDraws = 0;
        static uint64_t s_lastLoops = 0;
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard lock(s_mutex);
        if (s_lines >= 20000 || s_lastLog.size() > 256)
            return;
        auto [entry, isNew] = s_lastLog.try_emplace(camera, now);
        if (!isNew && now - entry->second < std::chrono::seconds(1))
            return;
        entry->second = now;
        ++s_lines;
        const auto value = [&](uint32_t offset) {
            const uint32_t bits = PPC_LOAD_U32(frame + offset);
            float f;
            memcpy(&f, &bits, sizeof(f));
            return f;
        };
        const uint32_t draws = g_drawCount;
        const uint64_t loops = s_sceneLoops;
        const double perFrame = loops > s_lastLoops ? double(draws - s_lastDraws) / double(loops - s_lastLoops) : 0.0;
        s_lastDraws = draws;
        s_lastLoops = loops;
        LOGI("Camera {:08X} view {:08X}{}: pos ({:.2f}, {:.2f}, {:.2f}) dir ({:.3f}, {:.3f}, {:.3f}) up ({:.3f}, {:.3f}, {:.3f}) | "
            "frustum {:.4f} {:.4f} {:.4f} {:.4f} near {:.3f} far {:.1f} flag {} | loop {} draws/frame {:.0f}",
            camera, view, isNew ? " NEW" : "", value(224), value(228), value(232), value(160), value(164), value(168),
            value(192), value(196), value(200), value(128), value(132), value(136), value(140), value(144), value(148),
            PPC_LOAD_U32(frame + 152), loops, perFrame);
    }
}

GAME_HOOK_ONE(sub_8254EEB8, VisibilitySetupHook)
GAME_HOOK_ONE(sub_82565060, SceneLoopHook)
GAME_HOOK_ONE(sub_82AB65E0, TileRectsHook)
GAME_HOOK_ONE(sub_824213D8, BeginTileHook)
GAME_HOOK_ONE(sub_825581A8, SceneDrawHook)
GAME_HOOK_ONE(sub_8262A9B0, ResolveHook)

GAME_HOOK_ONE(sub_8261E668, CreateVertexShaderHook)
GAME_HOOK_ONE(sub_8261E480, CreatePixelShaderHook)
GAME_HOOK_ONE(sub_826285A0, DrawVerticesHook)
GAME_HOOK_ONE(sub_826289B8, DrawIndexedVerticesHook)
GAME_HOOK_ONE(sub_82627F78, DrawVerticesUPHook)
GAME_HOOK_ONE(sub_82628500, DrawIndexedVerticesUPHook)

#endif // XDROID360_NATIVE_RENDERER
