"""Checks for legal-value metadata in the generated INPUT reference."""

import unittest

from generate_input_main import generate_parameter_markdown


class InputDomainDocumentationTest(unittest.TestCase):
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

    def test_array_requirements_link_the_parameter_without_its_index(self):
        rendered = generate_parameter_markdown(
            {"name": "calculation", "type": "String",
             "requirements": "When calculation==get_wf: require out_dos[0] in [0, 2] and out_chg[0]==1"},
            {"calculation": "#calculation", "out_dos": "#out_dos", "out_chg": "#out_chg"},
        )
        self.assertIn("[`out_dos`](#out_dos)[0] in [0, 2]", rendered)
        self.assertIn("[`out_chg`](#out_chg)[0]==1", rendered)


if __name__ == "__main__":
    unittest.main()
