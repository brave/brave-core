# A system header opens a group of its own, ahead of the quoted ones; the
# second system header joins the group the first one opened.
cxx.includes(add = ["<vector>", "<map>"])
