#include "platform/input_delete_flow.h"

#include <algorithm>

namespace radiolog {

void DeleteFlow::planning() {
    step = Step::Planning;
    confirmSelected = false;
    since = -1;
}

void DeleteFlow::planned(bool allowed) {
    if (allowed) { step = Step::Confirm; }
    else { fail(false); }
}

void DeleteFlow::fail(bool offerRetry) {
    step = Step::Failed;
    retry = offerRetry;
    confirmSelected = false;
    since = -1;
}

DeleteFlow::Effect DeleteFlow::handle(Action action, Phase phase, bool modified, int64_t nowMs) {
    if (action == Action::Filter) {
        if (step == Step::Hold) {
            if (phase == Phase::Press && !modified) { since = nowMs; }
            else if (phase == Phase::Release) { since = -1; }
        }
        return Effect::None;
    }
    if (phase != Phase::Press || modified) { return Effect::None; }
    switch (step) {
    case Step::Planning:
        return action == Action::Back ? Effect::Close : Effect::None;
    case Step::Confirm:
        if (action == Action::Left) { confirmSelected = false; }
        else if (action == Action::Right) { confirmSelected = true; }
        else if (action == Action::Back) { return Effect::Close; }
        else if (action == Action::Confirm) {
            if (!confirmSelected) { return Effect::Close; }
            step = Step::Hold;
            since = -1;
        }
        return Effect::None;
    case Step::Hold:
        return action == Action::Back ? Effect::Close : Effect::None;
    case Step::Working:
        return Effect::None;        // nada interrompe a exclusao
    case Step::Failed:
        if (retry && (action == Action::Left || action == Action::Right)) { confirmSelected = action == Action::Right; }
        else if (action == Action::Back) { return Effect::Close; }
        else if (action == Action::Confirm) { return retry && confirmSelected ? Effect::Retry : Effect::Close; }
        return Effect::None;
    }
    return Effect::None;
}

DeleteFlow::Effect DeleteFlow::tick(bool buttonDown, int64_t nowMs) {
    if (!holding()) { return Effect::None; }
    if (!buttonDown) {
        since = -1;
        return Effect::None;
    }
    if (nowMs - since < HOLD_MS) { return Effect::None; }
    since = -1;
    step = Step::Working;
    return Effect::Execute;
}

float DeleteFlow::progress(int64_t nowMs) const {
    return holding() ? std::min(1.0f, (float)(nowMs - since) / HOLD_MS) : 0.0f;
}

}
