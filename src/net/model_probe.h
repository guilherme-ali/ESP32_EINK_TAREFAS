#pragma once
#include <cstdint>

namespace ModelProbe {
// GET https://generativelanguage.googleapis.com/v1beta/models/<model> com a chave
// no cabecalho x-goog-api-key. Devolve true somente com HTTP 200 e
// supportedGenerationMethods contendo "bidiGenerateContent". Modelo ou chave
// invalidos (vazios, com '/', espaco ou controle) falham sem abrir conexao.
bool liveModelAvailable(const char *apiKey, const char *model, uint32_t timeoutMs);
}
