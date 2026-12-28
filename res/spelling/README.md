# Words of the spelling check

* **words.txt**: American and British English, from [SCOWL](http://wordlist.aspell.net/) (size 60, the Debian packages
  `wamerican` and `wbritish`). It is in lowercase and without the forms with 's, accents and crude words. Its license is
  in `COPYRIGHT`. The words have to stay sorted by their bytes, as `LC_ALL=C sort -u` does.
* **vesc.txt**: words that are common in the documentation, the packages and the comments of the source code of VESC, the
  most common ones first. It has the technical words that are not in words.txt, and is used to choose between several
  suggestions. New technical words can be added anywhere.
