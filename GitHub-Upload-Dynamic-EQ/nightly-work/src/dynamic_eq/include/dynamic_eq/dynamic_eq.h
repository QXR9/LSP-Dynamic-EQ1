#ifndef DYNAMIC_EQ_H
#define DYNAMIC_EQ_H

#include <private/plugins/dynamic_eq_dsp.h>

namespace lsp
{
    namespace dynamic_eq
    {
        // Compatibility name for the eight-band LSP DynamicFilters bank.
        using FilterBank = dsp::DynamicFilterBank;
    }
}

#endif
