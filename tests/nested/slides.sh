#!/bin/bash
# slides.sh FILE.fodp: a talk of five slides, each with a colour of its own (see COLOURS in talk.sh), so that a picture tells which one is shown.
{
  cat <<'X'
<?xml version="1.0" encoding="UTF-8"?>
<office:document xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0"
 xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0"
 xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0"
 xmlns:presentation="urn:oasis:names:tc:opendocument:xmlns:presentation:1.0"
 office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.presentation"><office:automatic-styles>
<style:page-layout style:name="L"><style:page-layout-properties fo:page-width="32cm" fo:page-height="18cm" fo:margin-top="0cm" fo:margin-bottom="0cm" fo:margin-left="0cm" fo:margin-right="0cm"/></style:page-layout>
<style:style style:name="T" style:family="paragraph"><style:text-properties fo:font-size="40pt" fo:color="#ffffff"/></style:style>
<style:style style:name="G" style:family="graphic"><style:graphic-properties draw:fill="none" draw:stroke="none"/></style:style>
X
  n=0; for c in a03030 30a030 3030a0 a0a030 a030a0; do n=$((n + 1))
    echo "<style:style style:name=\"d$n\" style:family=\"drawing-page\"><style:drawing-page-properties draw:background-size=\"full\" draw:fill=\"solid\" draw:fill-color=\"#$c\"/></style:style>"
  done
  echo '</office:automatic-styles><office:master-styles><style:master-page style:name="M" style:page-layout-name="L"/></office:master-styles><office:body><office:presentation>'
  for n in 1 2 3 4 5; do
    echo "<draw:page draw:name=\"Slide $n\" draw:style-name=\"d$n\" draw:master-page-name=\"M\"><draw:frame draw:style-name=\"G\" svg:x=\"3cm\" svg:y=\"4cm\" svg:width=\"26cm\" svg:height=\"10cm\"><draw:text-box>"
    echo "<text:p text:style-name=\"T\">Slide $n of a small talk</text:p><text:p text:style-name=\"T\">The quick brown fox jumps</text:p><text:p text:style-name=\"T\">over the lazy dog</text:p></draw:text-box></draw:frame></draw:page>"
  done
  echo '</office:presentation></office:body></office:document>'
} >"$1"
