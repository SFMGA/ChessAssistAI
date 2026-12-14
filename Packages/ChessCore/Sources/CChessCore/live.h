// Live play: session policy (what assistance a session may show) and the position
// synchroniser that turns per-frame board observations into confirmed moves.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "game.h"

namespace chessassist {

// ---------------------------------------------------------------- session policy

enum class SessionType {
    OfflineVsAI = 0,          // user against an engine on the app's own board
    EngineVsEngine,           // automated games on the app's own board
    LocalHumanVsHuman,        // two people on the app's own board
    AnalysisBoard,            // free analysis of a position
    TrainingPractice,         // exercises, hints
    PhysicalBoardTraining,    // camera on a real board, both players agreed to an assisted training game
    PhysicalBoardRecording,   // camera on a real board, recording only (competitive or unassisted games)
    ScreenCaptureRecording,   // ReplayKit capture of another app's board, recording only
    ImportedMediaReview,      // screenshots, photos or videos of finished games
};

enum class InputSource { AppBoard = 0, Camera, ScreenCapture, ImportedImage, ImportedVideo, Manual };

struct SessionCapabilities {
    bool sourceAllowed = false;
    bool liveEngineAnalysis = false;     // evaluation, candidate moves, arrows while the game is running
    bool liveHumanProbabilities = false;
    bool hints = false;
    bool automatedMoves = false;         // engine plays moves on the app's own board
    bool recording = true;
    bool postGameAnalysis = true;
    std::string assistanceLabel;         // always shown in the UI
    std::string reason;                  // why live assistance is off, when it is
};

// Live assistance is never offered for games that may involve another person who has not
// agreed to it: games captured from other apps, recording-only camera sessions and
// two-player games on this device. Those sessions record and can be analysed after the
// game ends.
SessionCapabilities capabilitiesFor(SessionType type, InputSource source, bool gameFinished);

// ---------------------------------------------------------------- synchroniser

struct FrameObservation {
    bool stable = false;      // no significant motion compared with the previous frame
    bool obstructed = false;  // hand or object over the board (from the vision layer)
    bool aligned = true;      // board grid still lines up (camera did not move)

    // Physical boards: per-square change versus the snapshot of the confirmed position
    // (0 = unchanged .. 1), and optionally versus the snapshot before the last move.
    bool hasChangeScores = false;
    std::array<float, 64> change{};
    bool hasPreviousChange = false;
    std::array<float, 64> changeVsPrevious{};

    // Digital boards (or a piece classifier): label per square and its confidence.
    bool hasLabels = false;
    std::array<char, 64> labels{};
    std::array<float, 64> confidence{};
};

struct SyncConfig {
    float changeThreshold = 0.30f;       // square counts as changed above this score
    float labelConfidence = 0.15f;       // minimum classifier confidence per square
    int stableFramesRequired = 3;        // consecutive stable frames agreeing on the same result
    int maxUnexplainedFrames = 15;       // stable frames with an unexplained change before warning
    char defaultPromotion = 'q';
};

enum class SyncEventType {
    None,
    WaitingForStability,
    Obstructed,
    MisalignedBoard,       // recalibrate
    MoveApplied,
    TakebackApplied,
    AmbiguousMove,         // several legal moves fit; ask the user
    UnexplainedChange,     // something changed that no legal move explains
    PromotionAssumed,      // move applied with the default promotion piece; confirm with the user
};

struct SyncEvent {
    SyncEventType type = SyncEventType::None;
    std::string uci;
    std::string san;
    std::vector<std::string> candidates;  // for AmbiguousMove
    std::vector<int> squares;             // changed or uncertain squares
};

class LiveSynchronizer {
public:
    LiveSynchronizer() = default;
    explicit LiveSynchronizer(const Game& game, SyncConfig config = SyncConfig());

    SyncEvent process(const FrameObservation& frame);

    // Manual corrections from the user.
    bool applyUserMove(const std::string& uci, std::string& error);
    bool undoLastMove();

    const Game& game() const { return game_; }
    // Increments whenever the confirmed position changes; analysis results carry the
    // generation they were computed for and are discarded when it no longer matches.
    uint64_t generation() const { return generation_; }
    // True when the vision layer must take a new reference snapshot (after any change).
    bool needsNewReference() const { return needsReference_; }
    void referenceTaken() { needsReference_ = false; }

private:
    struct Candidate {
        std::string uci;
        double score;
    };
    SyncEvent decide(const FrameObservation& frame, std::string& key);
    SyncEvent fromChangeScores(const FrameObservation& frame);
    SyncEvent fromLabels(const FrameObservation& frame);
    void commit(const std::string& uci);

    Game game_;
    SyncConfig config_;
    uint64_t generation_ = 0;
    bool needsReference_ = true;
    std::string pendingKey_;
    int pendingCount_ = 0;
    int unexplainedFrames_ = 0;
};

// Squares whose appearance changes when `move` is played (from, to, captured pawn for
// en passant, both rook squares for castling).
std::vector<int> squaresTouchedBy(const Position& pos, const Move& move);

}  // namespace chessassist
