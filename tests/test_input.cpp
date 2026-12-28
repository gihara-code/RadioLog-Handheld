#include <doctest.h>

#include "platform/input.h"
#include "platform/input_script.h"

#include <initializer_list>

using namespace radiolog;

namespace {

ButtonSet keys(std::initializer_list<Button> list) {
    ButtonSet set;
    for (Button b : list) { set.set((size_t)b); }
    return set;
}

struct Pad {
    InputMapper mapper;
    std::vector<ActionEvent> at(uint64_t ms, std::initializer_list<Button> list) {
        std::vector<ActionEvent> out;
        mapper.update(keys(list), ms, out);
        return out;
    }
};

bool is(const std::vector<ActionEvent>& out, Action a, Phase p = Phase::Press, bool modified = false) {
    return out.size() == 1 && out[0].action == a && out[0].phase == p && out[0].modified == modified;
}

}

TEST_CASE("mapa padrao e soltura") {
    Pad pad;
    CHECK(is(pad.at(0, { Button::A }), Action::Confirm));
    CHECK(is(pad.at(10, {}), Action::Confirm, Phase::Release));
    CHECK(is(pad.at(20, { Button::L2 }), Action::Next));
    pad.at(30, {});
    CHECK(is(pad.at(40, { Button::R1 }), Action::SectionPrevious));
    pad.at(50, {});
    CHECK(pad.at(60, { Button::L3 }).empty());
}

TEST_CASE("trocas A/B e X/Y") {
    Pad pad;
    ControlConfig config;
    config.swapAB = config.swapXY = true;
    pad.mapper.setConfig(config);
    CHECK(is(pad.at(0, { Button::A }), Action::Back));
    pad.at(1, {});
    CHECK(is(pad.at(2, { Button::X }), Action::Annotate));
    CHECK(buttonFor(config, Action::Confirm) == Button::B);
    CHECK(buttonFor(config, Action::Filter) == Button::Y);
    CHECK(buttonFor(config, Action::Exit) == Button::None);
}

TEST_CASE("repeticao: 320 ms, 95 ms e 48 ms depois de 1,5 s") {
    Pad pad;
    pad.at(1000, { Button::Down });
    CHECK(*pad.mapper.nextDeadlineMs() == 1320);
    CHECK(pad.at(1319, { Button::Down }).empty());
    CHECK(is(pad.at(1320, { Button::Down }), Action::Down, Phase::Repeat));
    CHECK(*pad.mapper.nextDeadlineMs() == 1415);
    uint64_t now = 1415, last = 1320, fast = 0;
    while (now < 3500) {
        auto out = pad.at(now, { Button::Down });
        REQUIRE(out.size() == 1);
        CHECK(out[0].heldMs == now - 1000);
        if (now > 2600) {
            CHECK(now - last == 48);
            fast++;
        }
        else if (now < 2500) {
            CHECK(now - last == 95);
        }
        last = now;
        now = *pad.mapper.nextDeadlineMs();
    }
    CHECK(fast > 10);
    CHECK(is(pad.at(now, {}), Action::Down, Phase::Release));
    CHECK(!pad.mapper.nextDeadlineMs());
}

TEST_CASE("laco atrasado nao vira rajada") {
    Pad pad;
    pad.at(0, { Button::Down });
    CHECK(pad.at(5000, { Button::Down }).size() == 1);
    CHECK(pad.at(5001, { Button::Down }).empty());
}

TEST_CASE("alternate sozinho age ao soltar; como modificador nao") {
    Pad pad;
    CHECK(pad.at(0, { Button::Select }).empty());
    CHECK(!pad.mapper.nextDeadlineMs());
    auto out = pad.at(200, {});
    CHECK(is(out, Action::Alternate));
    CHECK(out[0].heldMs == 200);

    pad.at(300, { Button::Select });
    CHECK(is(pad.at(310, { Button::Select, Button::A }), Action::Confirm, Phase::Press, true));
    CHECK(is(pad.at(320, { Button::Select }), Action::Confirm, Phase::Release, true));
    CHECK(pad.at(330, {}).empty());

    // mesmo um botao sem funcao consome o Alternate
    pad.at(400, { Button::Select });
    pad.at(410, { Button::Select, Button::L3 });
    pad.at(420, { Button::Select });
    CHECK(pad.at(430, {}).empty());

    // apertado depois de outro botao preso: tambem nao age
    pad.at(500, { Button::Left });
    pad.at(510, { Button::Left, Button::Select });
    CHECK(pad.at(520, { Button::Left }).empty());
}

TEST_CASE("alternate + menu = sair") {
    Pad pad;
    CHECK(is(pad.at(0, { Button::Select, Button::Start }), Action::Exit, Phase::Press, true));
    CHECK(pad.at(1000, { Button::Select, Button::Start }).empty());
}

TEST_CASE("L1 + R1 por 3 s restaura, com qualquer mapeamento") {
    Pad pad;
    ControlConfig config;
    REQUIRE(bindAction(config, Action::Confirm, Button::L1));
    pad.mapper.setConfig(config);
    CHECK(pad.at(0, { Button::L1 }).size() == 1);
    CHECK(pad.at(50, { Button::L1, Button::R1 }).empty());
    CHECK(pad.mapper.resetProgress(500) == 0.0f);
    CHECK(*pad.mapper.nextDeadlineMs() == 1050);
    pad.mapper.reset();             // troca de tela no meio nao cancela
    CHECK(pad.at(1550, { Button::L1, Button::R1 }).empty());
    CHECK(pad.mapper.resetProgress(1550) == doctest::Approx(0.5f));
    CHECK(*pad.mapper.nextDeadlineMs() > 1550);
    CHECK(is(pad.at(3050, { Button::L1, Button::R1 }), Action::ResetControls));
    CHECK(pad.at(9000, { Button::L1, Button::R1 }).empty());
    CHECK(!pad.mapper.nextDeadlineMs());
    CHECK(pad.at(9100, { Button::R1 }).empty());
    CHECK(pad.at(9900, { Button::R1 }).empty());    // o que sobrou fica inerte
    CHECK(pad.at(9910, {}).empty());
    CHECK(pad.at(9920, { Button::R1 }).size() == 1);
}

TEST_CASE("reset e setConfig deixam os botoes presos inertes") {
    Pad pad;
    pad.at(0, { Button::Down });
    pad.mapper.reset();
    CHECK(!pad.mapper.nextDeadlineMs());
    CHECK(pad.at(1000, { Button::Down }).empty());
    CHECK(pad.at(1001, {}).empty());
    CHECK(is(pad.at(1002, { Button::Down }), Action::Down));

    pad.at(1003, {});
    pad.at(1004, { Button::Select });
    pad.mapper.setConfig(ControlConfig());
    CHECK(pad.at(1005, {}).empty());
}

TEST_CASE("remapeamento troca os dois botoes e recusa fixos") {
    ControlConfig config;
    REQUIRE(bindAction(config, Action::Confirm, Button::Y));
    CHECK(buttonFor(config, Action::Confirm) == Button::Y);
    CHECK(buttonFor(config, Action::Annotate) == Button::A);

    config.swapAB = true;
    REQUIRE(bindAction(config, Action::Filter, Button::B)); // botao apertado
    CHECK(buttonFor(config, Action::Filter) == Button::B);
    Pad pad;
    pad.mapper.setConfig(config);
    CHECK(is(pad.at(0, { Button::B }), Action::Filter));

    CHECK(!bindAction(config, Action::Up, Button::A));
    CHECK(!bindAction(config, Action::Exit, Button::A));
    CHECK(!bindAction(config, Action::Confirm, Button::Left));
    CHECK(!bindAction(config, Action::Confirm, Button::None));
}

TEST_CASE("JSON: ida e volta e partes invalidas") {
    ControlConfig config;
    config.profile = "airx";
    config.swapXY = true;
    REQUIRE(bindAction(config, Action::Previous, Button::R3));
    ControlConfig back = controlsFromJson(controlsToJson(config));
    CHECK(back.profile == "airx");
    CHECK(back.swapXY);
    CHECK(back.bindings == config.bindings);

    const ControlConfig standard;
    CHECK(controlsFromJson("").bindings == standard.bindings);
    CHECK(controlsFromJson("[1]").profile == "auto");
    CHECK(controlsFromJson("{\"profile\":\"x\",\"swapAB\":1}").swapAB == false);
    CHECK(controlsFromJson("{\"profile\":\"x\"}").profile == "auto");
    for (const char* bad : { "{\"bindings\":{\"confirm\":\"b\"}}", "{\"bindings\":{\"confirm\":\"up\"}}",
             "{\"bindings\":{\"confirm\":3}}", "{\"bindings\":{\"back\":\"zz\"}}" }) {
        CHECK(controlsFromJson(bad).bindings == standard.bindings);
    }
    CHECK(controlsFromJson("{\"swapAB\":true,\"bindings\":{\"confirm\":\"b\"}}").swapAB);
}

TEST_CASE("perfis e deteccao") {
    CHECK(detectProfile("Anbernic RG35XX H anbernic,rg35xx-h allwinner,sun50i-h700") == "rg35xxh");
    CHECK(detectProfile("Powkiddy X55 powkiddy,x55 rockchip,rk3566") == "x55");
    CHECK(detectProfile("Mangmi Air X qcom,sm6115") == "airx");
    CHECK(detectProfile("GameConsole R36S rockchip,rk3326") == "r36s");
    CHECK(detectProfile("Anbernic RG35XX Plus") == "");
    ControlConfig config;
    CHECK(std::string(effectiveProfile(config, "airx").id) == "airx");
    CHECK(effectiveProfile(config, "airx").xboxLayout);
    CHECK(std::string(effectiveProfile(config, "").id) == "auto");
    config.profile = "r36s";
    CHECK(std::string(effectiveProfile(config, "airx").id) == "r36s");
    config.profile = "custom";
    CHECK(std::string(effectiveProfile(config, "x55").id) == "x55");
}

TEST_CASE("roteiro de botoes") {
    std::vector<std::string> errors;
    auto steps = parseScript("2:down; 3:confirm;5:shot=/tmp/a+b@c.png;6:quit;bad;1:zz;x:a;4.5:select+a@0.5",
        &errors);
    CHECK(errors == std::vector<std::string>{ "bad", "1:zz", "x:a" });
    REQUIRE(steps.size() == 10);
    CHECK(steps[0].atMs == 2000);
    CHECK(steps[0].button == Button::Down);
    CHECK(steps[1].kind == ScriptStep::Kind::Up);
    CHECK(steps[1].atMs == 2100);
    CHECK(steps[1].press == steps[0].press);
    CHECK(steps[2].action == Action::Confirm);
    CHECK(steps[4].button == Button::Select);
    CHECK(steps[5].button == Button::A);
    CHECK(steps[5].atMs == 4530);
    CHECK(steps[6].path == "/tmp/a+b@c.png");
    CHECK(steps[7].button == Button::A);        // solta primeiro
    CHECK(steps[7].atMs == 5030);
    CHECK(steps[8].button == Button::Select);
    CHECK(steps[9].kind == ScriptStep::Kind::Quit);
}

TEST_CASE("zona morta e gatilho") {
    CHECK(filterAxis(0.19f) == 0.0f);
    CHECK(filterAxis(-0.6f) == doctest::Approx(-0.5f));
    CHECK(filterAxis(1.2f) == 1.0f);
    CHECK(!triggerDown(0.4f, false));
    CHECK(triggerDown(0.4f, true));
    CHECK(!triggerDown(0.1f, true));
}

TEST_CASE("x55: so o controle virtual Sony tem as letras pela posicao") {
    CHECK(facesByPosition("x55", 0x054c));
    CHECK_FALSE(facesByPosition("x55", 0x0000));
    CHECK_FALSE(facesByPosition("rg35xxh", 0x054c));
    CHECK_FALSE(facesByPosition("", 0x054c));
}
