"""Checks for legal-value metadata in the generated INPUT reference."""

import unittest

from generate_input_main import generate_parameter_markdown


class InputDomainDocumentationTest(unittest.TestCase):
    def test_vector_tuple_alias_and_atomic_contracts_are_rendered(self):
        rendered = generate_parameter_markdown(
            {'name': 'example', 'empty_string': True, 'default_resolution': {
                'fallback': {'formula': 'repeat(context_species, 2)'},
                'context': 'atomic', 'pending': '0', 'partial': '0 8',
                'token_counts': [1, 2], 'normalization': 'dir(value)',
                'length': '2', 'repeat_single': True,
                'aliases': [{'from': 'old', 'to': 'new'}],
                'constraints': [{'formula': 'value >= 0', 'message': 'nonnegative'}]}}, {})
        for expected in ('bare keyword', 'atomic boundary', 'automatic marker is `0`',
                         'Accepts 1, 2 tokens', 'components of `[0 8]`',
                         'One supplied value repeats', 'Alias `old` resolves to `new`',
                         'dir(value)', 'nonnegative'):
            self.assertIn(expected, rendered)

    def test_default_formula_and_presence_share_registry_references(self):
        rendered = generate_parameter_markdown(
            {'name': 'ecutwfc', 'default_value': 'stale prose must not win',
             'default_resolution': {'fallback': {'value': 50}, 'cases': [
                 {'role': 'default', 'supplied': 'ecutrho', 'reference': 'ecutrho', 'factor': 0.25},
                 {'role': 'default', 'omitted': 'ecutrho', 'when': 'basis_type==lcao', 'value': 100}]}},
            {'ecutrho': '#ecutrho', 'basis_type': '#basis-type'},
        )
        self.assertIn('[`ecutrho`](#ecutrho) is explicitly supplied', rendered)
        self.assertIn('0.25 × [`ecutrho`](#ecutrho)', rendered)
        self.assertIn('[`ecutrho`](#ecutrho) is omitted and [`basis_type`](#basis-type)==lcao', rendered)
        self.assertIn('| Otherwise | `50` |', rendered)
        self.assertNotIn('stale prose', rendered)

    def test_required_default_and_inactive_storage_are_distinct(self):
        rendered = generate_parameter_markdown(
            {'name': 'cal_stress', 'default_resolution': {
                'fallback': {'value': False}, 'cases': [
                    {'role': 'required', 'when': 'md_type==npt', 'required_by': 'md_type', 'value': True}]}},
            {'md_type': '#md-type'},
        )
        self.assertIn('(required by [`md_type`](#md-type)) | `true` |', rendered)
        self.assertIn('Requirements also apply to explicit input', rendered)
        inactive = generate_parameter_markdown(
            {'name': 'inactive', 'default_resolution': {'fallback': {'inactive': True}}}, {})
        self.assertIn('Inactive; no public default', inactive)
        self.assertNotIn('-1', inactive)

    def test_integer_choices_include_zero(self):
        rendered = generate_parameter_markdown(
            {"name": "gga_grad", "type": "Integer", "allowed_values": [0, 1, 2]}, {}
        )
        self.assertIn("- **Allowed values**: 0, 1, 2", rendered)

    def test_ranges_and_requirements_share_reference_links(self):
        rendered = generate_parameter_markdown(
            {"name": "mixing_beta", "type": "Real", "value_rule": "value>=0",
             "requirements": "When noncolin==true: require nspin==4"},
            {"noncolin": "#noncolin", "nspin": "#nspin"},
        )
        self.assertIn("**Legal range**", rendered)
        self.assertIn("**Requirements**", rendered)
        self.assertIn("[`nspin`](#nspin)", rendered)

    def test_undeclared_domain_is_not_an_empty_restriction(self):
        rendered = generate_parameter_markdown({"name": "legacy", "type": "Real"}, {})
        self.assertNotIn("Allowed values", rendered)

    def test_overlapping_option_groups_collect_complete_requirements(self):
        rendered = generate_parameter_markdown(
            {"name": "mode", "requirements":
             "When mode in [fast, precise]: require forces==true; "
             "When mode in [precise, extended]: require stress==true"}, {},
        )
        rows = [line for line in rendered.splitlines() if line.startswith("|")][2:]
        self.assertEqual(rows, [
            "| `fast` | forces==true |",
            "| `precise` | forces==true and stress==true |",
            "| `extended` | stress==true |",
        ])

    def test_equivalent_complete_sets_merge_despite_rule_order_and_duplicates(self):
        rendered = generate_parameter_markdown(
            {"name": "mode", "requirements":
             "When mode==alpha: require forces==true; "
             "When mode==beta: require stress==true; "
             "When mode==alpha: require stress==true; "
             "When mode==beta: require forces==true; "
             "When mode==alpha: require forces==true"}, {},
        )
        rows = [line for line in rendered.splitlines() if line.startswith("|")][2:]
        self.assertEqual(rows, ["| `alpha`, `beta` | forces==true and stress==true |"])

    def test_compound_conditions_keep_context_and_render_linked_table_cells(self):
        rendered = generate_parameter_markdown(
            {"name": "calculation", "default_value": "scf", "requirements":
             "When calculation==md and (ensemble in [npt, msst] or solver==lj): "
             "require stress==true and (pressure<0 or automatic==true); "
             "When calculation==md: require forces==true; "
             "When calculation==md: require limit<10 or unlimited==true"},
            {name: "#" + name for name in
             ("calculation", "ensemble", "solver", "stress", "pressure",
              "automatic", "forces", "limit", "unlimited", "md")},
        )
        self.assertIn("**Requirements**\n\n| Option / condition | Requirements |", rendered)
        rows = [line for line in rendered.splitlines() if line.startswith("|")][2:]
        self.assertEqual(rows, [
            "| `md` | [`forces`](#forces)==true and "
            "([`limit`](#limit)&lt;10 or [`unlimited`](#unlimited)==true) |",
            "| [`calculation`](#calculation)==md and "
            "([`ensemble`](#ensemble) in [npt, msst] or [`solver`](#solver)==lj) | "
            "[`stress`](#stress)==true and "
            "([`pressure`](#pressure)&lt;0 or [`automatic`](#automatic)==true) |",
        ])
        self.assertNotIn("[`md`](#md)", rendered)
        self.assertIn(rows[-1] + "\n\n- **Default**: scf", rendered)


if __name__ == "__main__":
    unittest.main()
