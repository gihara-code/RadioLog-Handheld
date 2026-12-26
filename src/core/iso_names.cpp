// Nomes em pt-BR para os seletores de pais (ISO 3166) e idioma (ISO 639).
#include "core/format.h"

#include <algorithm>

namespace radiolog {

namespace {

    const char* const COUNTRIES =
        "Afeganistão|África do Sul|Albânia|Alemanha|Andorra|Angola|Antígua e Barbuda|Arábia Saudita|Argélia|"
        "Argentina|Armênia|Aruba|Austrália|Áustria|Azerbaijão|Bahamas|Bahrein|Bangladesh|Barbados|Belarus|Bélgica|"
        "Belize|Benim|Bermudas|Bolívia|Bósnia e Herzegovina|Botsuana|Brasil|Brunei|Bulgária|Burkina Faso|Burundi|"
        "Butão|Cabo Verde|Camarões|Camboja|Canadá|Catar|Cazaquistão|Chade|Chile|China|Chipre|Colômbia|Comores|"
        "Congo|Coreia do Norte|Coreia do Sul|Costa do Marfim|Costa Rica|Croácia|Cuba|Curaçao|Dinamarca|Djibuti|"
        "Dominica|Egito|El Salvador|Emirados Árabes Unidos|Equador|Eritreia|Eslováquia|Eslovênia|Espanha|"
        "Essuatíni|Estados Unidos|Estônia|Etiópia|Fiji|Filipinas|Finlândia|França|Gabão|Gâmbia|Gana|Geórgia|"
        "Gibraltar|Granada|Grécia|Groenlândia|Guadalupe|Guam|Guatemala|Guiana|Guiana Francesa|Guiné|"
        "Guiné-Bissau|Guiné Equatorial|Haiti|Holanda (Países Baixos)|Honduras|Hong Kong|Hungria|Iêmen|"
        "Ilhas Cayman|Ilhas Cook|Ilhas Faroé|Ilhas Malvinas|Ilhas Marshall|Ilhas Salomão|Índia|Indonésia|Irã|"
        "Iraque|Irlanda|Islândia|Israel|Itália|Jamaica|Japão|Jordânia|Kiribati|Kosovo|Kuwait|Laos|Lesoto|"
        "Letônia|Líbano|Libéria|Líbia|Liechtenstein|Lituânia|Luxemburgo|Macau|Macedônia do Norte|Madagascar|"
        "Malásia|Malaui|Maldivas|Mali|Malta|Marrocos|Martinica|Maurício|Mauritânia|México|Mianmar|Micronésia|"
        "Moçambique|Moldávia|Mônaco|Mongólia|Montenegro|Namíbia|Nauru|Nepal|Nicarágua|Níger|Nigéria|Noruega|"
        "Nova Caledônia|Nova Zelândia|Omã|Palau|Palestina|Panamá|Papua-Nova Guiné|Paquistão|Paraguai|Peru|"
        "Polinésia Francesa|Polônia|Porto Rico|Portugal|Quênia|Quirguistão|Reino Unido|República Centro-Africana|"
        "República Democrática do Congo|República Dominicana|República Tcheca|Reunião|Romênia|Ruanda|Rússia|"
        "Saara Ocidental|Samoa|San Marino|Santa Helena|Santa Lúcia|São Cristóvão e Névis|São Tomé e Príncipe|"
        "São Vicente e Granadinas|Seicheles|Senegal|Serra Leoa|Sérvia|Singapura|Síria|Somália|Sri Lanka|Sudão|"
        "Sudão do Sul|Suécia|Suíça|Suriname|Tailândia|Taiwan|Tajiquistão|Tanzânia|Timor-Leste|Togo|Tonga|"
        "Trinidad e Tobago|Tunísia|Turcomenistão|Turquia|Tuvalu|Ucrânia|Uganda|Uruguai|Uzbequistão|Vanuatu|"
        "Vaticano|Venezuela|Vietnã|Zâmbia|Zimbábue";

    const char* const LANGUAGES =
        "Africâner|Aimará|Albanês|Alemão|Amárico|Árabe|Aramaico|Armênio|Assamês|Azerbaijano|Bambara|Basco|"
        "Bashkir|Bengali|Bielorrusso|Birmanês|Bislama|Bósnio|Bretão|Búlgaro|Butanês (dzonga)|"
        "Canarês|Cantonês|Catalão|Cazaque|Cebuano|Chamorro|Checheno|Chinês (mandarim)|Chona|Cingalês|Coreano|"
        "Córsico|Crioulo haitiano|Croata|Curdo|Dari|Dinamarquês|Diúla|Eslovaco|Esloveno|Espanhol|Esperanto|"
        "Estoniano|Faroês|Fijiano|Filipino (tagalo)|Finlandês|Francês|Frísio|Fula|Gaélico escocês|Galego|Galês|"
        "Georgiano|Grego|Groenlandês|Guarani|Guzerate|Hauçá|Havaiano|Hebraico|Híndi|Holandês|Húngaro|Iídiche|"
        "Igbo|Indonésio|Inglês|Interlíngua|Iorubá|Irlandês|Islandês|Italiano|Japonês|Javanês|Khmer|Kikongo|"
        "Kikuyu|Kimbundu|Kiribati|Kirundi|Latim|Laosiano|Letão|Lingala|Lituano|Luxemburguês|"
        "Macedônio|Malaiala|Malaio|Malgaxe|Maltês|Maori|Marata|Mongol|Nepalês|Norueguês|Oriá|Oromo|Pachto|"
        "Panjabi|Papiamento|Persa|Polonês|Português|Quíchua|Quiniaruanda|Quirguiz|Romani|Romanche|Romeno|Russo|"
        "Samoano|Sami|Sango|Sânscrito|Sérvio|Sessoto|Setsuana|Sindi|Somali|Suaíli|Suázi|Sueco|Sundanês|Tadjique|"
        "Tailandês|Taitiano|Tâmil|Tártaro|Tcheco|Telugo|Tétum|Tibetano|Tigrínia|Tok Pisin|Tonganês|Tsonga|Turco|"
        "Turcomeno|Twi|Ucraniano|Uigur|Umbundu|Urdu|Uzbeque|Venda|Vietnamita|Wolof|Xhosa|Zulu";

    std::vector<std::string> split(const char* list) {
        std::vector<std::string> out(1);
        for (const char* c = list; *c; ++c) {
            if (*c == '|') { out.emplace_back(); }
            else { out.back() += *c; }
        }
        std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) { return foldText(a) < foldText(b); });
        return out;
    }

}

const std::vector<std::string>& countryNames() {
    static const std::vector<std::string> names = split(COUNTRIES);
    return names;
}

const std::vector<std::string>& languageNames() {
    static const std::vector<std::string> names = split(LANGUAGES);
    return names;
}

}
