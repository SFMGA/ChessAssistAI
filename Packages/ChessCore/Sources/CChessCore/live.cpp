#include "live.h"

#include <algorithm>
#include <cstring>

namespace chessassist {

SessionCapabilities capabilitiesFor(SessionType type, InputSource source, bool gameFinished) {
    SessionCapabilities c;
    switch (type) {
        case SessionType::OfflineVsAI:
            c.sourceAllowed = source == InputSource::AppBoard;
            c.liveEngineAnalysis = c.liveHumanProbabilities = c.hints = true;
            c.automatedMoves = true;
            c.assistanceLabel = "Offline game against the computer";
            break;
        case SessionType::EngineVsEngine:
            c.sourceAllowed = source == InputSource::AppBoard;
            c.liveEngineAnalysis = c.liveHumanProbabilities = true;
            c.automatedMoves = true;
            c.assistanceLabel = "Engine match";
            break;
        case SessionType::AnalysisBoard:
            c.sourceAllowed = source == InputSource::AppBoard || source == InputSource::Manual ||
                              source == InputSource::ImportedImage;
            c.liveEngineAnalysis = c.liveHumanProbabilities = c.hints = true;
            c.assistanceLabel = "Analysis";
            break;
        case SessionType::TrainingPractice:
            c.sourceAllowed = source == InputSource::AppBoard || source == InputSource::Manual;
            c.liveEngineAnalysis = c.liveHumanProbabilities = c.hints = true;
            c.assistanceLabel = "Training";
            break;
        case SessionType::PhysicalBoardTraining:
            c.sourceAllowed = source == InputSource::Camera;
            c.liveEngineAnalysis = c.liveHumanProbabilities = c.hints = true;
            c.assistanceLabel = "ASSISTED training game: engine analysis is visible";
            break;
        case SessionType::LocalHumanVsHuman:
            c.sourceAllowed = source == InputSource::AppBoard;
            c.assistanceLabel = gameFinished ? "Game finished: analysis available" : "Two-player game: no assistance";
            c.reason = "Live assistance is off while two people play.";
            break;
        case SessionType::PhysicalBoardRecording:
            c.sourceAllowed = source == InputSource::Camera;
            c.assistanceLabel = gameFinished ? "Recording finished: analysis available" : "Recording only: no assistance";
            c.reason = "Recording-only sessions never show engine output during the game.";
            break;
        case SessionType::ScreenCaptureRecording:
            c.sourceAllowed = source == InputSource::ScreenCapture;
            c.assistanceLabel = gameFinished ? "Capture finished: analysis available" : "Recording only: no assistance";
            c.reason = "Games captured from other apps may be against other people, so the app only records them.";
            break;
        case SessionType::ImportedMediaReview:
            c.sourceAllowed = source == InputSource::ImportedImage || source == InputSource::ImportedVideo ||
                              source == InputSource::Manual;
            c.liveEngineAnalysis = c.liveHumanProbabilities = true;
            c.assistanceLabel = "Review of imported media";
            break;
    }
    if (!c.sourceAllowed) {
        c.liveEngineAnalysis = c.liveHumanProbabilities = c.hints = c.automatedMoves = false;
        c.recording = false;
        c.postGameAnalysis = false;
        c.reason = "This input source is not available for this session type.";
    } else if (!c.liveEngineAnalysis && gameFinished) {
        // After the game, review is always allowed.
        c.postGameAnalysis = true;
    } else if (!c.liveEngineAnalysis) {
        c.postGameAnalysis = false;  // becomes available when the game is finished
    }
    return c;
}

std::vector<int> squaresTouchedBy(const Position& pos, const Move& move) {
    std::vector<int> squares = {move.from, move.to};
    if (move.isEnPassant) squares.push_back((move.from / 8) * 8 + move.to % 8);
    if (move.isCastle) {
        int base = (move.from / 8) * 8;
        bool kingSide = move.to % 8 == 6;
        squares.push_back(base + (kingSide ? 7 : 0));
        squares.push_back(base + (kingSide ? 5 : 3));
    }
    (void)pos;
    return squares;
}

LiveSynchronizer::LiveSynchronizer(const Game& game, SyncConfig config) : game_(game), config_(config) {}

void LiveSynchronizer::commit(const std::string& uci) {
    std::string error;
    if (game_.playUci(uci, error)) {
        ++generation_;
        needsReference_ = true;
    }
}

bool LiveSynchronizer::applyUserMove(const std::string& uci, std::string& error) {
    if (!game_.playUci(uci, error)) return false;
    ++generation_;
    needsReference_ = true;
    pendingKey_.clear();
    pendingCount_ = 0;
    return true;
}

bool LiveSynchronizer::undoLastMove() {
    if (!game_.undo()) return false;
    ++generation_;
    needsReference_ = true;
    pendingKey_.clear();
    pendingCount_ = 0;
    return true;
}

SyncEvent LiveSynchronizer::fromChangeScores(const FrameObservation& f) {
    SyncEvent ev;
    std::vector<int> changed;
    for (int sq = 0; sq < 64; ++sq)
        if (f.change[sq] > config_.changeThreshold) changed.push_back(sq);
    if (changed.empty()) return ev;

    // Takeback: the board looks like the snapshot from before the last move.
    if (f.hasPreviousChange && game_.plyCount() > 0) {
        int stillDifferent = 0;
        for (int sq = 0; sq < 64; ++sq) stillDifferent += f.changeVsPrevious[sq] > config_.changeThreshold;
        if (stillDifferent == 0) {
            ev.type = SyncEventType::TakebackApplied;
            return ev;
        }
    }

    const Position& pos = game_.position();
    std::vector<Candidate> candidates;
    for (const Move& m : game_.legalMoves()) {
        std::vector<int> touched = squaresTouchedBy(pos, m);
        double score = 0;
        bool allTouchedChanged = true;
        for (int sq : touched) {
            bool isChanged = f.change[sq] > config_.changeThreshold;
            // Castling rook squares and the en passant square must change too, but the
            // king/pawn squares carry the decision.
            if (!isChanged) allTouchedChanged = false;
            score += isChanged ? f.change[sq] : -1.0;
        }
        for (int sq : changed)
            if (std::find(touched.begin(), touched.end(), sq) == touched.end()) score -= 1.0 + f.change[sq];
        if (allTouchedChanged) candidates.push_back(Candidate{moveToUci(m), score});
    }
    if (candidates.empty()) {
        ev.type = SyncEventType::UnexplainedChange;
        ev.squares = changed;
        return ev;
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
    // Several moves share the same squares (promotions to different pieces): same from/to.
    double top = candidates[0].score;
    std::vector<std::string> tied;
    for (const Candidate& c : candidates)
        if (c.score >= top - 1e-6) tied.push_back(c.uci);
    bool allPromotionsOfOneMove = tied.size() > 1;
    for (const std::string& u : tied) allPromotionsOfOneMove = allPromotionsOfOneMove && u.size() == 5 &&
                                                              u.compare(0, 4, tied[0], 0, 4) == 0;
    if (tied.size() > 1 && !allPromotionsOfOneMove) {
        ev.type = SyncEventType::AmbiguousMove;
        ev.candidates = tied;
        ev.squares = changed;
        return ev;
    }
    // A move that touches fewer squares than changed is still unexplained (e.g. a knocked piece).
    if (top < 0) {
        ev.type = SyncEventType::UnexplainedChange;
        ev.squares = changed;
        return ev;
    }
    ev.type = allPromotionsOfOneMove ? SyncEventType::PromotionAssumed : SyncEventType::MoveApplied;
    ev.uci = allPromotionsOfOneMove ? tied[0].substr(0, 4) + config_.defaultPromotion : tied[0];
    return ev;
}

SyncEvent LiveSynchronizer::fromLabels(const FrameObservation& f) {
    SyncEvent ev;
    std::vector<int> uncertain;
    for (int sq = 0; sq < 64; ++sq)
        if (f.confidence[sq] < config_.labelConfidence) uncertain.push_back(sq);
    auto matches = [&](const Position& p) {
        for (int sq = 0; sq < 64; ++sq) {
            if (f.confidence[sq] < config_.labelConfidence) continue;
            if (f.labels[sq] != p.board[sq]) return false;
        }
        return true;
    };
    const Position& pos = game_.position();
    if (uncertain.size() > 8) {
        ev.type = SyncEventType::UnexplainedChange;
        ev.squares = uncertain;
        return ev;
    }
    if (matches(pos)) return ev;  // nothing new

    // One move?
    std::vector<std::string> fits;
    for (const Move& m : legalMoves(pos))
        if (matches(applyMove(pos, m))) fits.push_back(moveToUci(m));
    if (fits.size() == 1) {
        ev.type = SyncEventType::MoveApplied;
        ev.uci = fits[0];
        return ev;
    }
    if (fits.size() > 1) {
        ev.type = SyncEventType::AmbiguousMove;
        ev.candidates = fits;
        ev.squares = uncertain;
        return ev;
    }
    // Two moves (a frame was missed): only accept a unique path.
    std::vector<std::pair<std::string, std::string>> paths;
    for (const Move& a : legalMoves(pos)) {
        Position mid = applyMove(pos, a);
        for (const Move& b : legalMoves(mid))
            if (matches(applyMove(mid, b))) paths.emplace_back(moveToUci(a), moveToUci(b));
        if (paths.size() > 1) break;
    }
    if (paths.size() == 1) {
        ev.type = SyncEventType::MoveApplied;
        ev.uci = paths[0].first + " " + paths[0].second;
        return ev;
    }
    // Takeback to the previous position.
    if (game_.plyCount() > 0) {
        const Position& previous = game_.positions()[game_.plyCount() - 1];
        if (matches(previous)) {
            ev.type = SyncEventType::TakebackApplied;
            return ev;
        }
    }
    ev.type = SyncEventType::UnexplainedChange;
    for (int sq = 0; sq < 64; ++sq)
        if (f.confidence[sq] >= config_.labelConfidence && f.labels[sq] != pos.board[sq]) ev.squares.push_back(sq);
    return ev;
}

SyncEvent LiveSynchronizer::decide(const FrameObservation& f, std::string& key) {
    SyncEvent ev = f.hasLabels ? fromLabels(f) : fromChangeScores(f);
    key = std::to_string(static_cast<int>(ev.type)) + ":" + ev.uci;
    for (const std::string& c : ev.candidates) key += "," + c;
    return ev;
}

SyncEvent LiveSynchronizer::process(const FrameObservation& f) {
    SyncEvent ev;
    if (!f.aligned) {
        pendingCount_ = 0;
        ev.type = SyncEventType::MisalignedBoard;
        return ev;
    }
    if (f.obstructed) {
        pendingCount_ = 0;
        ev.type = SyncEventType::Obstructed;
        return ev;
    }
    if (!f.stable || (!f.hasChangeScores && !f.hasLabels)) {
        pendingCount_ = 0;
        ev.type = SyncEventType::WaitingForStability;
        return ev;
    }
    std::string key;
    SyncEvent decided = decide(f, key);
    if (decided.type == SyncEventType::None) {
        pendingKey_.clear();
        pendingCount_ = 0;
        unexplainedFrames_ = 0;
        return decided;
    }
    if (key == pendingKey_) {
        ++pendingCount_;
    } else {
        pendingKey_ = key;
        pendingCount_ = 1;
    }
    if (pendingCount_ < config_.stableFramesRequired) {
        ev.type = SyncEventType::WaitingForStability;
        return ev;
    }
    switch (decided.type) {
        case SyncEventType::MoveApplied:
        case SyncEventType::PromotionAssumed: {
            size_t space = decided.uci.find(' ');
            if (space == std::string::npos) {
                decided.san = moveToSan(game_.position(), [&] {
                    Move m;
                    findLegalMoveByUci(game_.position(), decided.uci, m);
                    return m;
                }());
                commit(decided.uci);
            } else {
                std::string first = decided.uci.substr(0, space), second = decided.uci.substr(space + 1);
                Move m1;
                findLegalMoveByUci(game_.position(), first, m1);
                std::string san = moveToSan(game_.position(), m1);
                commit(first);
                Move m2;
                findLegalMoveByUci(game_.position(), second, m2);
                decided.san = san + " " + moveToSan(game_.position(), m2);
                commit(second);
            }
            unexplainedFrames_ = 0;
            break;
        }
        case SyncEventType::TakebackApplied:
            if (game_.plyCount() > 0) decided.uci = moveToUci(game_.moveAt(game_.plyCount() - 1));
            undoLastMove();
            unexplainedFrames_ = 0;
            break;
        case SyncEventType::UnexplainedChange:
            // Only report once the change has persisted, so adjusting a piece is ignored.
            if (++unexplainedFrames_ < config_.maxUnexplainedFrames) {
                ev.type = SyncEventType::WaitingForStability;
                return ev;
            }
            break;
        default:
            break;
    }
    pendingKey_.clear();
    pendingCount_ = 0;
    return decided;
}

}  // namespace chessassist
