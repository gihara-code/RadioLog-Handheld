#pragma once

#include "core/types.h"

#include <cstdint>
#include <string>

// Unico lugar com chamadas POSIX de arquivo. Alvo: Linux (host = WSL/Linux).

namespace radiolog {

struct FileStat {
    uint64_t size = 0;
    int64_t mtimeNs = 0;
    uint64_t inode = 0;
    uint64_t device = 0;
    bool regular = false;           // lstat: links simbolicos nao sao regulares
};

Opt<FileStat> statFile(const std::string& path);
// Limite evita ler um arquivo gigante renomeado para .json.
Opt<std::string> readFile(const std::string& path, size_t maxBytes = 8u << 20);
// temporario no mesmo diretorio + fsync + rename + fsync do diretorio.
Status writeFileAtomic(const std::string& path, const std::string& bytes);
Status syncDirectory(const std::string& path);
// Falso em FAT, exFAT e FUSE, onde o inode de um arquivo parado pode mudar.
bool hasStableInodes(const std::string& path);
Status makeDirectories(const std::string& path);
// Subpastas visiveis em ordem alfabetica, para o seletor de pasta.
std::vector<std::string> listDirectories(const std::string& path);
// Nome simples: nao vazio, sem '/', '\\', NUL e diferente de "." e "..".
bool isPlainFileName(const std::string& name);
std::string joinPath(const std::string& directory, const std::string& name);

struct AppPaths {
    std::string dataDir;            // persistente: anotacoes, ajustes, diario
    std::string cacheDir;           // descartavel: catalogo, formas de onda
    std::string resourceDir;        // fontes, junto do binario
};
// RADIOLOG_DATA_DIR / RADIOLOG_CACHE_DIR; padrao em docs/architecture.md.
AppPaths resolveAppPaths(const std::string& executableDir);

}
