/*
 * LSP Dynamic EQ plugin UI registration.
 */

#include <private/meta/dynamic_eq.h>
#include <lsp-plug.in/plug-fw/ui.h>

namespace lsp
{
    namespace plugui
    {
        static const meta::plugin_t *plugin_uis[] =
        {
            &meta::dynamic_eq_mono,
            &meta::dynamic_eq_stereo,
            &meta::sc_dynamic_eq_mono,
            &meta::sc_dynamic_eq_stereo
        };

        static ui::Factory factory(plugin_uis, 4);
    }
}
