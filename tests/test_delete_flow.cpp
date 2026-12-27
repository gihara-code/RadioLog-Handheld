#include <doctest.h>

#include "platform/input_delete_flow.h"

using namespace radiolog;
using Effect = DeleteFlow::Effect;
using Step = DeleteFlow::Step;

namespace {

Effect press(DeleteFlow& flow, Action action, int64_t now = 0, bool modified = false) {
    return flow.handle(action, Phase::Press, modified, now);
}

void toHold(DeleteFlow& flow) {
    flow.planned(true);
    press(flow, Action::Right);
    press(flow, Action::Confirm);
    REQUIRE(flow.step == Step::Hold);
}

}

TEST_CASE("apertos repetidos de A nunca excluem") {
    DeleteFlow flow;
    flow.planned(true);
    CHECK(press(flow, Action::Confirm) == Effect::Close);     // foco em Cancelar
    toHold(flow);
    for (int i = 0; i < 20; ++i) {
        CHECK(press(flow, Action::Confirm, i * 500) == Effect::None);
        CHECK(flow.tick(true, i * 500) == Effect::None);
    }
    CHECK(flow.step == Step::Hold);
}

TEST_CASE("so segurar X por 2 s executa, uma vez") {
    DeleteFlow flow;
    toHold(flow);
    press(flow, Action::Filter, 1000);
    CHECK(flow.tick(true, 2999) == Effect::None);
    CHECK(flow.progress(2000) == doctest::Approx(0.5));
    CHECK(flow.tick(true, 3000) == Effect::Execute);
    CHECK(flow.step == Step::Working);
    CHECK(flow.tick(true, 9000) == Effect::None);
    CHECK(press(flow, Action::Back) == Effect::None);
}

TEST_CASE("soltar, soltar perdido ou SELECT zeram a contagem") {
    DeleteFlow flow;
    toHold(flow);
    press(flow, Action::Filter, 0);
    flow.handle(Action::Filter, Phase::Release, false, 1500);
    CHECK(flow.tick(true, 5000) == Effect::None);
    press(flow, Action::Filter, 6000);
    CHECK(flow.tick(false, 7000) == Effect::None);
    CHECK(flow.tick(true, 9000) == Effect::None);
    press(flow, Action::Filter, 10000, true);
    CHECK(flow.tick(true, 20000) == Effect::None);
    CHECK(press(flow, Action::Back) == Effect::Close);
}

TEST_CASE("falha: tentar de novo so com escolha explicita") {
    DeleteFlow flow;
    flow.planned(false);
    CHECK(flow.step == Step::Failed);
    CHECK(press(flow, Action::Confirm) == Effect::Close);
    flow.fail(true);
    CHECK(press(flow, Action::Confirm) == Effect::Close);
    press(flow, Action::Right);
    CHECK(press(flow, Action::Confirm) == Effect::Retry);
    flow.planning();
    CHECK(press(flow, Action::Back) == Effect::Close);
}
