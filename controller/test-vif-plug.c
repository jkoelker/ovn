/* Copyright (c) 2021, Canonical
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at:
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <config.h>
#include <errno.h>

#include "binding.h"
#include "lib/ovn-sb-idl.h"
#include "lib/vswitch-idl.h"
#include "vif-plug.h"
#include "vif-plug-provider.h"
#include "smap.h"
#include "sset.h"
#include "tests/ovstest.h"

bool vif_plug_handle_lport_vif(const struct sbrec_port_binding *pb,
                               struct vif_plug_ctx_in *vif_plug_ctx_in,
                               struct vif_plug_ctx_out *vif_plug_ctx_out,
                               bool can_unplug);

static bool
test_vif_plug_unable_port_prepare(
    const struct vif_plug_port_ctx_in *ctx_in OVS_UNUSED,
    struct vif_plug_port_ctx_out *ctx_out OVS_UNUSED)
{
    return false;
}

static void
test_vif_plug_unable_port_finish(
    const struct vif_plug_port_ctx_in *ctx_in OVS_UNUSED,
    struct vif_plug_port_ctx_out *ctx_out OVS_UNUSED)
{
}

static void
test_vif_plug_unable_port_ctx_destroy(
    const struct vif_plug_port_ctx_in *ctx_in OVS_UNUSED,
    struct vif_plug_port_ctx_out *ctx_out OVS_UNUSED)
{
}

static const struct vif_plug_class test_vif_plug_unable_class = {
    .type = "test-vif-plug-unable",
    .init = NULL,
    .destroy = NULL,
    .run = NULL,
    .vif_plug_get_maintained_iface_options = NULL,
    .vif_plug_port_prepare = test_vif_plug_unable_port_prepare,
    .vif_plug_port_finish = test_vif_plug_unable_port_finish,
    .vif_plug_port_ctx_destroy = test_vif_plug_unable_port_ctx_destroy,
};

static void
test_vif_plug(struct ovs_cmdl_context *ctx OVS_UNUSED)
{
    const struct vif_plug_class *vif_plug_class;

    ovs_assert(vif_plug_provider_unregister("dummy") == EINVAL);

    ovs_assert(!vif_plug_provider_register(&vif_plug_dummy_class));
    vif_plug_class = vif_plug_provider_get("dummy");
    ovs_assert(vif_plug_provider_register(&vif_plug_dummy_class) == EEXIST);

    ovs_assert(
        sset_contains(
            vif_plug_get_maintained_iface_options(vif_plug_class),
            "vif-plug-dummy-option"));

    struct vif_plug_port_ctx_in ctx_in = {
        .op_type = PLUG_OP_CREATE,
        .lport_name = "lsp1",
        .lport_options = SMAP_INITIALIZER(&ctx_in.lport_options),
    };
    struct vif_plug_port_ctx_out ctx_out;
    vif_plug_port_prepare(vif_plug_class, &ctx_in, &ctx_out);
    ovs_assert(!strcmp(ctx_out.name, "lsp1"));
    ovs_assert(!strcmp(ctx_out.type, "internal"));
    ovs_assert(!strcmp(smap_get(
            &ctx_out.iface_options, "vif-plug-dummy-option"), "value"));

    vif_plug_port_finish(vif_plug_class, &ctx_in, &ctx_out);
    vif_plug_port_ctx_destroy(vif_plug_class, &ctx_in, &ctx_out);
    vif_plug_provider_destroy_all();
}

static void
test_vif_plug_unable(struct ovs_cmdl_context *ctx OVS_UNUSED)
{
    struct sbrec_chassis chassis = { 0 };
    struct sbrec_port_binding pb = { 0 };
    struct ovsrec_interface iface = { 0 };
    struct local_binding lbinding = { 0 };
    struct shash local_bindings = SHASH_INITIALIZER(&local_bindings);
    struct shash deleted_iface_ids = SHASH_INITIALIZER(&deleted_iface_ids);
    struct shash changed_iface_ids = SHASH_INITIALIZER(&changed_iface_ids);
    struct vif_plug_ctx_in vif_plug_ctx_in = {
        .chassis_rec = &chassis,
        .local_bindings = &local_bindings,
    };
    struct vif_plug_ctx_out vif_plug_ctx_out = {
        .deleted_iface_ids = &deleted_iface_ids,
        .changed_iface_ids = &changed_iface_ids,
    };

    ovs_assert(!vif_plug_provider_register(&test_vif_plug_unable_class));

    pb.logical_port = CONST_CAST(char *, "lsp1");
    pb.requested_chassis = &chassis;
    smap_init(&pb.options);
    ovs_assert(vif_plug_handle_lport_vif(&pb, &vif_plug_ctx_in,
                                         &vif_plug_ctx_out, true));

    iface.name = CONST_CAST(char *, "iface1");
    smap_init(&iface.external_ids);
    smap_add(&iface.external_ids, "ovn-plugged",
             test_vif_plug_unable_class.type);

    lbinding.name = CONST_CAST(char *, "lsp1");
    lbinding.iface = &iface;
    ovs_list_init(&lbinding.binding_lports);
    shash_add(&local_bindings, pb.logical_port, &lbinding);

    ovs_assert(vif_plug_handle_lport_vif(&pb, &vif_plug_ctx_in,
                                         &vif_plug_ctx_out, true));
    ovs_assert(!shash_count(&deleted_iface_ids));
    ovs_assert(!shash_count(&changed_iface_ids));

    smap_destroy(&iface.external_ids);
    smap_destroy(&pb.options);
    shash_destroy(&local_bindings);
    shash_destroy(&changed_iface_ids);
    shash_destroy(&deleted_iface_ids);
    ovs_assert(!vif_plug_provider_unregister(
                   test_vif_plug_unable_class.type));
}

static void
test_vif_plug_main(int argc, char *argv[])
{
    set_program_name(argv[0]);
    static const struct ovs_cmdl_command commands[] = {
        {"run", NULL, 0, 0, test_vif_plug, OVS_RO},
        {"unable", NULL, 0, 0, test_vif_plug_unable, OVS_RO},
        {NULL, NULL, 0, 0, NULL, OVS_RO},
    };
    struct ovs_cmdl_context ctx;
    ctx.argc = argc - 1;
    ctx.argv = argv + 1;
    ovs_cmdl_run_command(&ctx, commands);
}

OVSTEST_REGISTER("test-vif-plug", test_vif_plug_main);
