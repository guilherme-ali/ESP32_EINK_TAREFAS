#pragma once
// Apenas declaracao antecipada. Uma suite que precise do stub completo de FS deve
// por -Itest/host/stubs antes de -Itest/host/epaper_stubs.
// Declaracao antecipada: basta para compilar todo_store.h sem o stub completo de FS.
namespace fs { class FS; }
