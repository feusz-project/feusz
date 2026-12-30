# /// script
# requires-python = ">=3.12"
# dependencies = ["numpy"]
#
# [tool.feusz]
# id = "example.categorical"
# name = "Categorical to numeric"
# version = "1.0.0"
# api = 1
# ///
"""Gives each different text of a dataset a number.

After StringCategorialToNumeric for Veusz by Thomas Efer. The numbers can be positions
on an axis or colours of points.
"""

import numpy as np

import feusz.plugin as fp


@fp.operation(
    "Categorical to numeric",
    outputs=["codes", fp.TextOut("categories"), "category_codes", "counts",
             fp.VariableOut("n_categories")],
)
def categorical_to_numeric(
    labels: fp.TextData("Texts"),
    order: fp.Choice("Order", ["Order of appearance", "Alphabetical"]) = "Order of appearance",
    start: fp.Integer("First number") = 1,
    blank_as_nan: fp.Switch("Empty texts are missing values") = True,
):
    """Number the different texts. `codes` has the number of each text, `categories` the
    different texts, `category_codes` their numbers and `counts` how often each is
    there: a bar chart can be made of the last three."""
    texts = [t.strip() for t in labels.data]
    there = [t for t in texts if t or not blank_as_nan]
    if not there:
        raise fp.Error("There are no texts")
    categories = list(dict.fromkeys(there))
    if order == "Alphabetical":
        categories.sort()
    number = {t: start + i for i, t in enumerate(categories)}
    return {
        "codes": [number.get(t, np.nan) for t in texts],
        "categories": fp.TextDataset(categories),
        "category_codes": list(number.values()),
        "counts": [there.count(t) for t in categories],
        "n_categories": fp.Value(len(categories)),
    }
