// the old address, /api/prowalk: installed copies and old links still start here
var page = "/prowalk/play";
module.exports = function () {
  return {
    status: 200,
    contentType: "text/html; charset=utf-8",
    body: '<!doctype html><html lang="en"><meta charset="utf-8"><title>prowalk</title>' +
      '<script>location.replace("' + page + '" + location.search);</script>' +
      '<meta http-equiv="refresh" content="0; url=' + page + '"><a href="' + page + '">prowalk</a></html>',
  };
};
