"""Material graph helpers for fitted signs."""

import unreal as u
from material_graph_edit import quiet


def graph_nodes(mat):
    ed = u.MaterialEditingLibrary

    def expr(kind, **settings):
        node = ed.create_material_expression(mat, getattr(u, "MaterialExpression" + kind))
        for key, value in settings.items():
            quiet(node, key, value)
        return node

    def bind(prop, node, pin=""):
        assert ed.connect_material_property(node, pin, getattr(u.MaterialProperty, "MP_" + prop))

    def custom(prop, code, **inputs):
        node = expr("Custom", code=code, output_type=u.CustomMaterialOutputType.CMOT_FLOAT3)
        pins = []
        for key in inputs:
            pin = u.CustomInput()
            quiet(pin, "input_name", key)
            pins.append(pin)
        node.set_editor_property("inputs", pins)
        for key, source in inputs.items():
            assert ed.connect_material_expressions(source, "A" if key == "Cavity" else "", node, key)
        bind(prop, node)

    return expr, bind, custom
